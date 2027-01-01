// interp.c - c1's host interpreter of the intermediate form.
// Under -interp, once the program is generated and assembled, it runs each
// function's instructions as gen.c and the peephole pass left them, on a
// model of the PDP-1 written from DEC's PDP-1 handbook (F-15D) and the
// PDP-1D's documentation, never from the emulator.
//
// Every word has the address am1 gave it.
// A second assembly with -d writes the listing, whose words are the first
// memory image, the tape's, and the symbol table, whose labels place each
// function's instructions.
// Each label's address is checked against the count of the instructions
// before it, and each instruction against the word am1 assembled for it, so
// the IR run is the program the tape holds.
// A pointer is then the machine's number, and a return address one jmp i
// can use.
//
// Extend mode is always on, since crt0.am1 turns it on.
// An indirect word therefore gives a 16-bit address, and jsp and jda leave
// the overflow flag, the extend bit and the 16-bit return address in AC.
// The start-up and end of crt0.am1 are modeled from their headers'
// contracts, as are these run-time routines:
// - the byte routines of bytes.am1
// - the stack routines of stack.am1
// - the block routines of block.am1
// - console output, console.am1's putchar and block write, to the punch
// - the fault routines of fault.am1, abort and -heapcheck's __c1_heapfault
//   among them
// - the exit routines
// Anything else the program runs, such as an IOT, another run-time routine,
// an overlay or __asm, stops it "not modeled" when it runs, not when it is
// linked.
// So do raise's __c1_sigraise and a division by zero or abort in a program
// with signals (C1_SIGNAL), whose dispatch in signal.am1 is not modeled.

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "emit.h"
#include "gen.h"
#include "interp.h"
#include "ir.h"
#include "tree.h"

#define MEM_WORDS 0200000
#define WORD_MASK 0777777UL
#define SIGN_BIT 0400000UL
#define ADDR_MASK 0177777UL
#define EXTEND_BIT 0200000UL
#define PAIR_MASK 0777777777777ULL
#define PAIR_SIGN 0400000000000ULL
#define SYM_BUCKETS 4096
#define MAX_REPORTS 8

// What an instruction of the IR is to the model.
typedef enum XOp
{
    X_LAC, X_DAC, X_DAP, X_DIP, X_ADD, X_SUB, X_AND, X_IOR, X_XOR, X_LIO, X_DIO, X_DZM,
    X_IDX, X_ISP, X_SAD, X_SAS, X_MUL, X_DIV, X_LAW, X_JMP, X_JSP, X_JDA,
    X_CLA, X_CLI, X_CMA, X_CLC, X_NOP, X_HLT, X_LAI, X_LIA, X_SKIP, X_SHIFT,
    X_DATA, X_ASM, X_OVCALL, X_IOT, X_UNMODELED
} XOp;

// The shifts and rotates, by register and how.
typedef enum ShiftKind
{
    SH_RAL, SH_RAR, SH_SAL, SH_SAR, SH_RIL, SH_RIR, SH_SIL, SH_SIR,
    SH_RCL, SH_RCR, SH_SCL, SH_SCR
} ShiftKind;

// The skip group's conditions, its address bits (F15D, Skip Group).
enum
{
    SK_ZERO_AC = 0100,
    SK_PLUS_AC = 0200,
    SK_MINUS_AC = 0400,
    SK_ZERO_OV = 01000,
    SK_PLUS_IO = 02000
};

// A modeled run-time routine, entered at its address.
typedef enum Handler
{
    H_NONE,
    H_LDB, H_STB, H_PUSH, H_POP, H_POPX, H_MCPY, H_MCLR, H_PUTCHAR, H_GETC,
    H_FDIV, H_FAULT, H_EXIT, H_ABORT, H_MAINRET, H_ENDDONE, H_HEAPFAULT, H_SCHK, H_STAG,
    H_CONWRITE, H_CONRUN, H_ATNEXT
} Handler;

// How a step leaves the run.
typedef enum Outcome
{
    OUT_GO,                     // keep running
    OUT_ENDED,                  // the program ended
    OUT_STOPPED                 // not modeled, the step limit, or an
                                // internal error
} Outcome;

// One instruction of the IR at its address, decoded for the model.
typedef struct XInsn
{
    const Insn *iP;
    const FuncInfo *fnP;
    unsigned addr;
    XOp op;
    int ind;                    // through the word, "i W" or "jmp i"
    int pool;                   // a pool literal, "[x]", val its value
    int negImm;                 // law i N
    int bad;                    // the operand could not be evaluated
    long val;                   // the operand's value, an address or a
                                // number
    unsigned long skipBits;     // a skip's conditions
    int invert;                 // a skip with "i", its sense reversed
    ShiftKind shift;
    int count;                  // a shift's places
    const char *nameP;          // the mnemonic, for a stop's report
    int code6;                  // a memory reference's opcode, bits 0-5
} XInsn;

// A symbol from am1's table.
// A name a bank's copy defines again, as in bytes.am1, has one entry a
// bank, chained by sameP.
typedef struct ISym
{
    const char *nameP;
    unsigned addr;
    const char *fileP;          // the run-time source defining it, or NULL
    int overlay;                // the label of a function in an overlay
    struct ISym *sameP;
    struct ISym *hashP;
    struct ISym *atP;           // the next symbol at the same address
} ISym;

// A #define of the program's header, such as C1_CONS_PUNCH or
// C1_STFIRST 0123.
typedef struct Define
{
    const char *nameP;
    const char *valueP;
    struct Define *nextP;
} Define;

int gInterpNoCarry = 0;
long gInterpSteps = INTERP_DEFAULT_STEPS;

static unsigned long gMem[MEM_WORDS];
static XInsn *gCodePP[MEM_WORDS];
static unsigned char gHandlerAt[MEM_WORDS];
static ISym *gSymAtPP[MEM_WORDS];
static ISym *gSymHashPP[SYM_BUCKETS];
static ISym *gRtHashPP[SYM_BUCKETS];
static Define *gDefinesP = NULL;

static unsigned long gAC;
static unsigned long gIO;
static int gOV;
static unsigned gPC;
static long gSteps;
static const XInsn *gLastP;
static int gClosing;
static const char *gEndHowP;
static unsigned gStopAddr;
// Under C1_ATSTART, the next #pragma atstart function to run, and main's
// start, which runs after the last (startUp, atStartNext).
static int gAtStartNext;
static unsigned gMainAddr;

// Names.

// Returns the bucket of a name in the symbol tables.
static unsigned
hashName(const char *nameP, size_t len)
{
unsigned h;
size_t i;

    h = 5381u;
    for( i = 0; i < len; i++ )
    {
        h = ((h * 33u) ^ (unsigned char)nameP[i]);
    }
    return ( h % SYM_BUCKETS );
}

// Returns the first symbol of the name, its other banks' copies chained
// after it, or NULL for none.
static ISym *
symFirst(ISym **tablePP, const char *nameP, size_t len)
{
ISym *sP;

    for( sP = tablePP[hashName(nameP, len)]; sP; sP = sP->hashP )
    {
        if( (strlen(sP->nameP) == len) && (strncmp(sP->nameP, nameP, len) == 0) )
        {
            return sP;
        }
    }
    return NULL;
}

// Adds a symbol at an address, or a run-time label's file with addr
// unused.
// Returns the symbol.
static ISym *
symAdd(ISym **tablePP, const char *nameP, unsigned addr)
{
ISym *sP;
ISym *firstP;

    sP = treeAlloc(sizeof(ISym));
    sP->nameP = treeStrdup(nameP);
    sP->addr = ( addr & ADDR_MASK );
    firstP = symFirst(tablePP, nameP, strlen(nameP));
    if( firstP )
    {
        sP->sameP = firstP->sameP;
        firstP->sameP = sP;
    }
    else
    {
        sP->hashP = tablePP[hashName(nameP, strlen(nameP))];
        tablePP[hashName(nameP, strlen(nameP))] = sP;
    }
    return sP;
}

// Finds the address of a name seen from a bank, the bank's copy, else the
// one definition, else that of the bank the program starts in.
// Returns 0 when the name is undefined or ambiguous, 1 with *addrP set
// otherwise.
static int
symFind(const char *nameP, size_t len, int bank, unsigned *addrP)
{
ISym *sP;
ISym *startP;
int count;

    startP = NULL;
    count = 0;
    for( sP = symFirst(gSymHashPP, nameP, len); sP; sP = sP->sameP )
    {
        if( (int)(sP->addr >> 12) == bank )
        {
            *addrP = sP->addr;
            return 1;
        }
        if( (int)(sP->addr >> 12) == gHomeBank )
        {
            startP = sP;
        }
        *addrP = sP->addr;
        count++;
    }
    if( count == 1 )
    {
        return 1;
    }
    if( startP )
    {
        *addrP = startP->addr;
        return 1;
    }
    return 0;
}

// Finds the address of a run-time or start-up word by name, in bank 0 or the
// home bank.
// Returns 1 with *addrP set, or 0 with a report when it is missing.
static int
wordOf(const char *nameP, unsigned *addrP)
{
    if( symFind(nameP, strlen(nameP), gHomeBank, addrP) )
    {
        return 1;
    }
    fprintf(stderr, "c1: -interp: internal error: the symbol %s is not in am1's table\n", nameP);
    return 0;
}

// Returns the value of a #define of the header, or NULL when it is not
// defined.
static const char *
defineOf(const char *nameP)
{
Define *dP;

    for( dP = gDefinesP; dP; dP = dP->nextP )
    {
        if( strcmp(dP->nameP, nameP) == 0 )
        {
            return dP->valueP;
        }
    }
    return NULL;
}

// Operand expressions.

static int evalSum(const char **pPP, int bank, unsigned here, long *valueP);

// Evaluates a factor, which is an octal number, a character constant, a
// name with an optional ":bank", ".", a parenthesized sum, or a negated
// factor.
// Returns nonzero with *valueP set when it can be evaluated.
static int
evalFactor(const char **pPP, int bank, unsigned here, long *valueP)
{
const char *pP;
const char *nameP;
size_t nameLen;
unsigned addr;
long value;
int tagBank;

    pP = *pPP;
    if( *pP == '(' )
    {
        pP++;
        if( !evalSum(&pP, bank, here, valueP) || (*pP != ')') )
        {
            return 0;
        }
        *pPP = pP + 1;
        return 1;
    }
    if( *pP == '-' )
    {
        pP++;
        if( !evalFactor(&pP, bank, here, valueP) )
        {
            return 0;
        }
        *valueP = -*valueP;
        *pPP = pP;
        return 1;
    }
    if( (*pP == '\'') && pP[1] && (pP[2] == '\'') )
    {
        *valueP = (unsigned char)pP[1];
        *pPP = pP + 3;
        return 1;
    }
    if( (*pP >= '0') && (*pP <= '9') )
    {
        value = 0;
        while( (*pP >= '0') && (*pP <= '9') )
        {
            if( *pP > '7' )
            {
                return 0;
            }
            value = ((value * 8) + (*pP - '0'));
            pP++;
        }
        if( isalpha((unsigned char)*pP) || (*pP == '_') )
        {
            return 0;
        }
        *valueP = value;
        *pPP = pP;
        return 1;
    }
    if( (*pP == '.') && !(isalnum((unsigned char)pP[1]) || (pP[1] == '_')) )
    {
        *valueP = (long)here;
        *pPP = pP + 1;
        return 1;
    }
    if( isalpha((unsigned char)*pP) || (*pP == '_') )
    {
        nameP = pP;
        while( isalnum((unsigned char)*pP) || (*pP == '_') )
        {
            pP++;
        }
        nameLen = (size_t)(pP - nameP);
        tagBank = bank;
        if( *pP == ':' )
        {
            pP++;
            tagBank = 0;
            if( (*pP < '0') || (*pP > '7') )
            {
                return 0;
            }
            while( (*pP >= '0') && (*pP <= '7') )
            {
                tagBank = ((tagBank * 8) + (*pP - '0'));
                pP++;
            }
        }
        if( !symFind(nameP, nameLen, tagBank, &addr) )
        {
            return 0;
        }
        *valueP = (long)addr;
        *pPP = pP;
        return 1;
    }
    return 0;
}

// Evaluates factors joined by * and /.
// Returns nonzero with *valueP set when they can be evaluated.
static int
evalProduct(const char **pPP, int bank, unsigned here, long *valueP)
{
long right;
char op;

    if( !evalFactor(pPP, bank, here, valueP) )
    {
        return 0;
    }
    while( (**pPP == '*') || (**pPP == '/') )
    {
        op = **pPP;
        (*pPP)++;
        if( !evalFactor(pPP, bank, here, &right) )
        {
            return 0;
        }
        if( op == '*' )
        {
            *valueP = (*valueP * right);
        }
        else
        {
            if( right == 0 )
            {
                return 0;
            }
            *valueP = (*valueP / right);
        }
    }
    return 1;
}

// Evaluates products joined by + and -.
// Returns nonzero with *valueP set when they can be evaluated.
static int
evalSum(const char **pPP, int bank, unsigned here, long *valueP)
{
long right;
char op;

    if( !evalProduct(pPP, bank, here, valueP) )
    {
        return 0;
    }
    while( (**pPP == '+') || (**pPP == '-') )
    {
        op = **pPP;
        (*pPP)++;
        if( !evalProduct(pPP, bank, here, &right) )
        {
            return 0;
        }
        *valueP = ( (op == '+')?(*valueP + right):(*valueP - right) );
    }
    return 1;
}

// Evaluates the whole of textP as seen from the instruction at here.
// Returns nonzero with *valueP set when it can be.
static int
evalText(const char *textP, unsigned here, long *valueP)
{
const char *pP;

    pP = textP;
    if( !evalSum(&pP, (int)(here >> 12), here, valueP) || (*pP != '\0') )
    {
        return 0;
    }
    return 1;
}

// Returns 18 bits of a value.
// A negative is its magnitude's complement, as am1 folds it.
static unsigned long
wordOfValue(long value)
{
    if( value < 0 )
    {
        return ( (~(unsigned long)(-value)) & WORD_MASK );
    }
    return ( (unsigned long)value & WORD_MASK );
}

// Decoding.

// A mnemonic's model, its operation and, for a memory reference, its
// opcode's bits 0-5, the indirect bit clear (F15D, operation codes).
typedef struct XName
{
    const char *nameP;
    XOp op;
    int code6;
    unsigned long bits;         // a skip's conditions, an operate's word
    ShiftKind shift;
} XName;

static const XName gNames[] =
{
    { "lac", X_LAC, 020, 0, 0 },
    { "dac", X_DAC, 024, 0, 0 },
    { "dap", X_DAP, 026, 0, 0 },
    { "dip", X_DIP, 030, 0, 0 },
    { "add", X_ADD, 040, 0, 0 },
    { "sub", X_SUB, 042, 0, 0 },
    { "and", X_AND, 002, 0, 0 },
    { "ior", X_IOR, 004, 0, 0 },
    { "xor", X_XOR, 006, 0, 0 },
    { "lio", X_LIO, 022, 0, 0 },
    { "dio", X_DIO, 032, 0, 0 },
    { "dzm", X_DZM, 034, 0, 0 },
    { "idx", X_IDX, 044, 0, 0 },
    { "isp", X_ISP, 046, 0, 0 },
    { "sad", X_SAD, 050, 0, 0 },
    { "sas", X_SAS, 052, 0, 0 },
    { "mul", X_MUL, 054, 0, 0 },
    { "div", X_DIV, 056, 0, 0 },
    { "law", X_LAW, 070, 0, 0 },
    { "jmp", X_JMP, 060, 0, 0 },
    { "jsp", X_JSP, 062, 0, 0 },
    { "jda", X_JDA, 016, 0, 0 },
    { "cla", X_CLA, 0, 0760200, 0 },
    { "cli", X_CLI, 0, 0764000, 0 },
    { "cma", X_CMA, 0, 0761000, 0 },
    { "clc", X_CLC, 0, 0761200, 0 },
    { "nop", X_NOP, 0, 0760000, 0 },
    { "hlt", X_HLT, 0, 0760400, 0 },
    { "lai", X_LAI, 0, 0760040, 0 },
    { "lia", X_LIA, 0, 0760020, 0 },
    { "sza", X_SKIP, 0, SK_ZERO_AC, 0 },
    { "spa", X_SKIP, 0, SK_PLUS_AC, 0 },
    { "sma", X_SKIP, 0, SK_MINUS_AC, 0 },
    { "szo", X_SKIP, 0, SK_ZERO_OV, 0 },
    { "spi", X_SKIP, 0, SK_PLUS_IO, 0 },
    { "ral", X_SHIFT, 0, 0661, SH_RAL },
    { "rar", X_SHIFT, 0, 0671, SH_RAR },
    { "sal", X_SHIFT, 0, 0665, SH_SAL },
    { "sar", X_SHIFT, 0, 0675, SH_SAR },
    { "ril", X_SHIFT, 0, 0662, SH_RIL },
    { "rir", X_SHIFT, 0, 0672, SH_RIR },
    { "sil", X_SHIFT, 0, 0666, SH_SIL },
    { "sir", X_SHIFT, 0, 0676, SH_SIR },
    { "rcl", X_SHIFT, 0, 0663, SH_RCL },
    { "rcr", X_SHIFT, 0, 0673, SH_RCR },
    { "scl", X_SHIFT, 0, 0667, SH_SCL },
    { "scr", X_SHIFT, 0, 0677, SH_SCR },
    { NULL, X_UNMODELED, 0, 0, 0 }
};

// Returns the words an IR entry assembles to, as the writers count them.
static int
insnWords(const Insn *iP)
{
    if( iP->raw )
    {
        return ( (iP->raw == 1)?1:0 );
    }
    if( iP->infoP )
    {
        return iP->infoP->words;
    }
    return 1;
}

// Decodes an instruction at its address for the model.
static void
decode(XInsn *xP, const Insn *iP, const FuncInfo *fnP, unsigned addr)
{
char mnemonic[32];
const char *argP;
const char *spaceP;
char *innerP;
size_t len;
int opInd;
int i;

    memset(xP, 0, sizeof(*xP));
    xP->iP = iP;
    xP->fnP = fnP;
    xP->addr = addr;
    xP->nameP = iP->opP;
    if( iP->raw )
    {
        xP->op = X_ASM;
        return;
    }
    if( iP->opP[0] == '\0' )
    {
        xP->op = X_DATA;
        return;
    }
    if( strcmp(iP->opP, "%%ovcall") == 0 )
    {
        xP->op = X_OVCALL;
        return;
    }
    if( iP->infoP && (iP->infoP->flags & OPF_IOT) )
    {
        xP->op = X_IOT;
        return;
    }
    if( (strcmp(iP->opP, "szo i spa sma") == 0) && !iP->argP )
    {
        // The flag clear (gen.c's CLEAR_OV) has the skips' conditions or'd,
        // inverted by the i, so it never skips.
        xP->op = X_SKIP;
        xP->skipBits = ( SK_ZERO_OV | SK_PLUS_AC | SK_MINUS_AC );
        xP->invert = 1;
        return;
    }
    if( ((strcmp(iP->opP, "sza sma") == 0) || (strcmp(iP->opP, "sza sma i") == 0)) && !iP->argP )
    {
        // A comparison's combined skip, on AC +0 or its sign set, or with i
        // on neither.
        xP->op = X_SKIP;
        xP->skipBits = ( SK_ZERO_AC | SK_MINUS_AC );
        xP->invert = ( iP->opP[7] != '\0' );
        return;
    }
    // The mnemonic, and an "i" after it ("jmp i", "sza i").
    spaceP = strchr(iP->opP, ' ');
    len = ( spaceP?(size_t)(spaceP - iP->opP):strlen(iP->opP) );
    if( len >= sizeof(mnemonic) )
    {
        xP->op = X_UNMODELED;
        return;
    }
    memcpy(mnemonic, iP->opP, len);
    mnemonic[len] = '\0';
    opInd = ( spaceP && (strcmp(spaceP, " i") == 0) );
    if( spaceP && !opInd )
    {
        xP->op = X_UNMODELED;
        return;
    }
    xP->op = X_UNMODELED;
    for( i = 0; gNames[i].nameP; i++ )
    {
        if( strcmp(gNames[i].nameP, mnemonic) == 0 )
        {
            xP->op = gNames[i].op;
            xP->code6 = gNames[i].code6;
            xP->skipBits = gNames[i].bits;
            xP->shift = gNames[i].shift;
            break;
        }
    }
    if( xP->op == X_UNMODELED )
    {
        return;
    }
    if( xP->op == X_SKIP )
    {
        xP->invert = opInd;
        if( iP->argP )
        {
            xP->op = X_UNMODELED;
        }
        return;
    }
    xP->ind = opInd;
    argP = iP->argP;
    if( xP->op == X_SHIFT )
    {
        if( argP && (argP[0] >= '1') && (argP[0] <= '9') && (argP[1] == 's') && (argP[2] == '\0') )
        {
            xP->count = (argP[0] - '0');
        }
        else if( argP && evalText(argP, addr, &xP->val) )
        {
            for( i = 0; i < 9; i++ )
            {
                xP->count += (int)((xP->val >> i) & 1);
            }
        }
        else
        {
            xP->bad = 1;
        }
        return;
    }
    if( !argP )
    {
        if( (xP->op >= X_CLA) && (xP->op <= X_LIA) )
        {
            return;
        }
        xP->bad = 1;
        return;
    }
    if( (argP[0] == 'i') && (argP[1] == ' ') )
    {
        argP += 2;
        if( xP->op == X_LAW )
        {
            xP->negImm = 1;
        }
        else
        {
            xP->ind = 1;
        }
    }
    len = strlen(argP);
    if( (argP[0] == '[') && (len >= 2) && (argP[len - 1] == ']') )
    {
        innerP = treeAlloc(len);
        memcpy(innerP, argP + 1, len - 2);
        innerP[len - 2] = '\0';
        xP->pool = 1;
        argP = innerP;
    }
    if( !evalText(argP, addr, &xP->val) )
    {
        xP->bad = 1;
    }
}

// Returns nonzero when the word am1 assembled at the instruction's address
// is the instruction.
// It checks the opcode of a memory reference, its address where banks.c
// has not rewritten it through a pool word, its pool word's value, and the
// whole word of an operate, a skip or a shift.
static int
wordMatches(const XInsn *xP, unsigned long word)
{
unsigned long expect;
unsigned long poolWord;
unsigned at;
int i;

    switch( xP->op )
    {
    case X_DATA:
    case X_ASM:
    case X_OVCALL:
    case X_IOT:
    case X_UNMODELED:
        return 1;
    case X_CLA:
    case X_CLI:
    case X_CMA:
    case X_CLC:
    case X_NOP:
    case X_HLT:
    case X_LAI:
    case X_LIA:
        for( i = 0; gNames[i].nameP; i++ )
        {
            if( gNames[i].op == xP->op )
            {
                return ( word == gNames[i].bits );
            }
        }
        return 0;
    case X_SKIP:
        expect = ( 0640000UL | xP->skipBits | (xP->invert?010000UL:0) );
        return ( word == expect );
    case X_SHIFT:
        for( i = 0; gNames[i].nameP; i++ )
        {
            if( (gNames[i].op == X_SHIFT) && (gNames[i].shift == xP->shift) )
            {
                expect = ( (gNames[i].bits << 9) | ((1UL << xP->count) - 1) );
                return ( word == expect );
            }
        }
        return 0;
    default:
        break;
    }
    if( xP->bad )
    {
        return 1;
    }
    // A law of an address outside bank 0 is written lac [x] (banks.c).
    if( ((word >> 12) & 076) != (unsigned long)(xP->code6 & 076) )
    {
        if( !((xP->op == X_LAW) && (((word >> 12) & 076) == 020)) )
        {
            return 0;
        }
    }
    at = ( (xP->addr & 0170000) | (unsigned)(word & 07777) );
    if( xP->op == X_JDA )
    {
        return ( (word & 07777) == ((unsigned long)xP->val & 07777) );
    }
    if( xP->op == X_LAW )
    {
        if( ((word >> 12) & 076) == 020 )
        {
            return ( gMem[at] == wordOfValue(xP->val) );
        }
        expect = ( xP->negImm?((~(unsigned long)xP->val) & WORD_MASK):wordOfValue(xP->val) );
        if( (word >> 12) & 1 )
        {
            return ( (xP->negImm != 0) && ((word & 07777) == ((unsigned long)xP->val & 07777)) );
        }
        return ( !xP->negImm && ((word & 07777) == (expect & 07777)) );
    }
    if( xP->pool )
    {
        // The word names the pool word holding the value, directly or,
        // for "i [x]", as the word through which it goes.
        poolWord = gMem[at];
        if( xP->ind && !((word >> 12) & 1) )
        {
            return 0;
        }
        return ( poolWord == wordOfValue(xP->val) );
    }
    if( ((word >> 12) & 1) && !xP->ind )
    {
        // Rewritten to go through a pool word holding the full address.
        return ( (gMem[at] & ADDR_MASK) == ((unsigned long)xP->val & ADDR_MASK) );
    }
    if( !((word >> 12) & 1) && xP->ind )
    {
        return 0;
    }
    if( !xP->ind && xP->iP->operandP && (xP->iP->operandP->kind == OPND_ABS) && (((unsigned long)xP->val ^ xP->addr) & 0170000) )
    {
        // A direct word reaches only its own bank, and this address is in
        // another.
        return 0;
    }
    return ( (word & 07777) == ((unsigned long)xP->val & 07777) );
}

// Reading am1's outputs.

// Returns nonzero when pP starts with six octal digits.
static int
sixOctal(const char *pP)
{
int i;

    for( i = 0; i < 6; i++ )
    {
        if( (pP[i] < '0') || (pP[i] > '7') )
        {
            return 0;
        }
    }
    return 1;
}

// Reads the listing's words, "  LINE: AAAAAA WWWWWW text", into memory.
// Returns nonzero when it cannot be read.
static int
readListing(const char *pathP)
{
char line[1024];
const char *pP;
unsigned long addr;
unsigned long word;
FILE *fP;

    fP = fopen(pathP, "r");
    if( !fP )
    {
        fprintf(stderr, "c1: -interp: cannot read the listing %s\n", pathP);
        return 1;
    }
    while( fgets(line, sizeof(line), fP) )
    {
        pP = line;
        while( *pP == ' ' )
        {
            pP++;
        }
        if( !isdigit((unsigned char)*pP) )
        {
            continue;
        }
        while( isdigit((unsigned char)*pP) )
        {
            pP++;
        }
        if( *pP != ':' )
        {
            continue;
        }
        pP++;
        while( *pP == ' ' )
        {
            pP++;
        }
        if( !sixOctal(pP) || (pP[6] != ' ') || !sixOctal(pP + 7) )
        {
            continue;
        }
        if( (pP[13] != ' ') && (pP[13] != '\n') && (pP[13] != '\0') && (pP[13] != '\r') )
        {
            continue;
        }
        // The listing gives an endloc a word, but it assembles none, and
        // one after a placed __asm is at a word of the block.
        if( strncmp(pP + 13, " endloc", 7) == 0 )
        {
            continue;
        }
        addr = strtoul(pP, NULL, 8);
        word = strtoul(pP + 7, NULL, 8);
        gMem[addr & ADDR_MASK] = ( word & WORD_MASK );
    }
    fclose(fP);
    return 0;
}

// Reads am1's symbol table, "AAAAAA T NAME LINE" after its three header
// lines.
// Returns nonzero when it cannot be read.
static int
readSymbols(const char *pathP)
{
char line[1024];
char name[512];
char type[16];
unsigned addr;
ISym *sP;
FILE *fP;

    fP = fopen(pathP, "r");
    if( !fP )
    {
        fprintf(stderr, "c1: -interp: cannot read the symbol table %s\n", pathP);
        return 1;
    }
    while( fgets(line, sizeof(line), fP) )
    {
        if( !sixOctal(line) )
        {
            continue;
        }
        if( sscanf(line, "%o %15s %511s", &addr, type, name) != 3 )
        {
            continue;
        }
        sP = symAdd(gSymHashPP, name, addr);
        sP->atP = gSymAtPP[sP->addr];
        gSymAtPP[sP->addr] = sP;
    }
    fclose(fP);
    return 0;
}

// Reads the C1_ defines at the head of the program's .am1.
// Returns nonzero when it cannot be read.
static int
readDefines(const char *pathP)
{
char line[1024];
char name[256];
char value[512];
Define *dP;
FILE *fP;
int n;

    fP = fopen(pathP, "r");
    if( !fP )
    {
        fprintf(stderr, "c1: -interp: cannot read %s\n", pathP);
        return 1;
    }
    while( fgets(line, sizeof(line), fP) )
    {
        if( strncmp(line, "#define C1_", 11) != 0 )
        {
            continue;
        }
        value[0] = '\0';
        n = sscanf(line + 8, "%255s %511s", name, value);
        if( n < 1 )
        {
            continue;
        }
        dP = treeAlloc(sizeof(Define));
        dP->nameP = treeStrdup(name);
        dP->valueP = treeStrdup(value);
        dP->nextP = gDefinesP;
        gDefinesP = dP;
    }
    fclose(fP);
    return 0;
}

// Reads the labels of the run-time sources, each with its file, so a stop
// can name the file of the routine it reached.
static void
readRuntimeLabels(const char *dirP)
{
char pathText[4096];
char line[1024];
struct dirent *eP;
const char *fileP;
size_t len;
DIR *dP;
FILE *fP;
char *pP;

    dP = opendir(dirP);
    if( !dP )
    {
        return;
    }
    while( (eP = readdir(dP)) )
    {
        len = strlen(eP->d_name);
        if( (len < 5) || (strcmp(eP->d_name + len - 4, ".am1") != 0) )
        {
            continue;
        }
        snprintf(pathText, sizeof(pathText), "%s/%s", dirP, eP->d_name);
        fP = fopen(pathText, "r");
        if( !fP )
        {
            continue;
        }
        fileP = treeStrdup(eP->d_name);
        while( fgets(line, sizeof(line), fP) )
        {
            pP = line;
            if( !(isalpha((unsigned char)*pP) || (*pP == '_')) )
            {
                continue;
            }
            while( isalnum((unsigned char)*pP) || (*pP == '_') )
            {
                pP++;
            }
            if( *pP != ',' )
            {
                continue;
            }
            *pP = '\0';
            if( !symFirst(gRtHashPP, line, strlen(line)) )
            {
                symAdd(gRtHashPP, line, 0)->fileP = fileP;
            }
        }
        fclose(fP);
    }
    closedir(dP);
}

// Returns the run-time file defining a name, or NULL when none does.
static const char *
runtimeFileOf(const char *nameP)
{
ISym *sP;

    sP = symFirst(gRtHashPP, nameP, strlen(nameP));
    return ( sP?sP->fileP:NULL );
}

// The address map.

static int gMapErrors;

// Reports a defect of the address map, the first few in full.
static void
mapError(const char *fmtP, const char *aP, unsigned x, unsigned y)
{
    if( gMapErrors < MAX_REPORTS )
    {
        fprintf(stderr, "c1: -interp: internal error: ");
        fprintf(stderr, fmtP, aP, x, y);
        fprintf(stderr, "\n");
    }
    gMapErrors++;
}

// Returns the words banks.c writes for an instruction of fnP's that calls
// into an automatic overlay, a jsp, or a tail call's jmp, written as am1's
// %%ovcall, with the tail call's jmp i through fnP's return word.
// Returns 0 for any other.
static int
autoOvlWords(const Insn *iP, const FuncInfo *fnP)
{
const FuncInfo *calleeP;

    if( fnP->ovlP || fnP->copied || !iP->opP || !iP->argP )
    {
        return 0;
    }
    if( (strcmp(iP->opP, "jsp") != 0) && !((iP->flags & INSN_TAIL) && (strcmp(iP->opP, "jmp") == 0)) )
    {
        return 0;
    }
    for( calleeP = gProgram.funcsP; calleeP; calleeP = calleeP->nextP )
    {
        if( calleeP->labelP && (strcmp(calleeP->labelP, iP->argP) == 0) )
        {
            break;
        }
    }
    if( !calleeP || !calleeP->ovlP || !calleeP->ovlP->automatic )
    {
        return 0;
    }
    return ( irOpInfo("%%ovcall")->words + ((iP->flags & INSN_TAIL)?1:0) );
}

// Places each instruction of a list at its address, from its first label's,
// counting the words of each entry.
// Every later label must fall where am1 put it, and every instruction must
// be the word am1 assembled there.
// Notes:
// - An __asm block's labels are local to it, by am1's local and endloc, so
//   am1's table has none of them, and the count places them.
// - A skip before an overlay call is written inverted with a jmp over the
//   call (bankSkipRewritten), so the list places the inverted skip and the
//   jmp, and checks the jmp's target once the call's words are counted.
static void
mapList(const Insn *firstP, const FuncInfo *fnP, int bank)
{
const Insn *iP;
Insn *invP;
XInsn *xP;
XInsn *jmpP;
unsigned labelAddr;
unsigned addr;
int placed;
int inLocal;
int prevSkips;
int words;
int ovlWords;
char text[600];

    placed = 0;
    inLocal = 0;
    prevSkips = 0;
    jmpP = NULL;
    addr = 0;
    for( iP = firstP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP )
        {
            continue;
        }
        if( iP->raw )
        {
            prevSkips = 0;
        }
        if( iP->raw == 2 )
        {
            if( strncmp(iP->opP, "local ", 6) == 0 )
            {
                inLocal = 1;
            }
            else if( strcmp(iP->opP, "endloc") == 0 )
            {
                inLocal = 0;
            }
        }
        if( !iP->opP && inLocal && placed )
        {
            continue;
        }
        if( !iP->opP )
        {
            if( !symFind(iP->labelP, strlen(iP->labelP), bank, &labelAddr) )
            {
                mapError("the label %s is not in am1's table", iP->labelP, 0, 0);
                continue;
            }
            if( placed && (labelAddr != addr) )
            {
                mapError("the label %s is at %06o, but its instructions count %06o", iP->labelP, labelAddr, addr);
            }
            addr = labelAddr;
            placed = 1;
            continue;
        }
        if( !placed )
        {
            mapError("an instruction of %s comes before its first label", fnP->labelP, 0, 0);
            return;
        }
        words = insnWords(iP);
        if( words == 0 )
        {
            prevSkips = iP->isSkip;
            continue;
        }
        xP = treeAlloc(sizeof(XInsn));
        // The casts drop const, which is safe since banks.c only reads the
        // entries.
        if( bankSkipRewritten((FuncInfo *)fnP, (Insn *)iP, prevSkips) )
        {
            invP = treeAlloc(sizeof(Insn));
            *invP = *iP;
            invP->opP = emitInvertedSkip(iP);
            invP->infoP = irOpInfo(invP->opP);
            decode(xP, invP, fnP, addr);
        }
        else
        {
            decode(xP, iP, fnP, addr);
        }
        if( (ovlWords = autoOvlWords(iP, fnP)) )
        {
            xP->op = X_OVCALL;
            xP->bad = 0;
            words = ovlWords;
        }
        if( !wordMatches(xP, gMem[addr]) )
        {
            snprintf(text, sizeof(text), "%s %s in %s", xP->iP->opP, iP->argP?iP->argP:"", fnP->labelP);
            mapError("%s at %06o is not the word am1 assembled there, %06o", text, addr, (unsigned)gMem[addr]);
        }
        gCodePP[addr & ADDR_MASK] = xP;
        addr = ( (addr & 0170000) | ((addr + (unsigned)words) & 07777) );
        if( xP->iP != iP )
        {
            // The jmp over the call, its target known after the call.
            jmpP = treeAlloc(sizeof(XInsn));
            jmpP->iP = iP;
            jmpP->fnP = fnP;
            jmpP->addr = addr;
            jmpP->op = X_JMP;
            jmpP->code6 = 060;
            jmpP->nameP = "jmp";
            gCodePP[addr & ADDR_MASK] = jmpP;
            addr = ( (addr & 0170000) | ((addr + 1) & 07777) );
            prevSkips = 0;
            continue;
        }
        if( (xP->op == X_OVCALL) && jmpP )
        {
            jmpP->val = addr;
            if( !wordMatches(jmpP, gMem[jmpP->addr]) )
            {
                mapError("the jmp over the overlay call in %s at %06o is not the word am1 assembled there, %06o", fnP->labelP, jmpP->addr, (unsigned)gMem[jmpP->addr]);
            }
            jmpP = NULL;
        }
        prevSkips = ( (xP->op == X_OVCALL)?0:iP->isSkip );
    }
}

// Builds the entries of a line of c1's text code, as the IR holds them.
// "NAME," is a label, "NAME, WORD" a label and a word of data, "op arg" an
// instruction, and a comment after "//" is dropped.
// Returns the entries, linked, or NULL for a line with none.
static Insn *
textEntries(const char *lineP)
{
char text[512];
char *pP;
char *endP;
char *commaP;
char *argP;
Insn *labelP;
Insn *iP;
size_t len;

    snprintf(text, sizeof(text), "%s", lineP);
    if( (pP = strstr(text, "//")) )
    {
        *pP = '\0';
    }
    pP = text;
    while( *pP == ' ' )
    {
        pP++;
    }
    len = strlen(pP);
    while( (len > 0) && ((pP[len - 1] == ' ') || (pP[len - 1] == '\n')) )
    {
        pP[--len] = '\0';
    }
    if( len == 0 )
    {
        return NULL;
    }
    labelP = NULL;
    commaP = strchr(pP, ',');
    if( commaP )
    {
        *commaP = '\0';
        labelP = treeAlloc(sizeof(Insn));
        labelP->labelP = treeStrdup(pP);
        pP = commaP + 1;
        while( *pP == ' ' )
        {
            pP++;
        }
        if( *pP == '\0' )
        {
            return labelP;
        }
        iP = treeAlloc(sizeof(Insn));
        iP->opP = "";
        iP->argP = treeStrdup(pP);
        iP->infoP = irOpInfo("");
        labelP->nextP = iP;
        return labelP;
    }
    iP = treeAlloc(sizeof(Insn));
    endP = strchr(pP, ' ');
    argP = NULL;
    if( endP )
    {
        *endP = '\0';
        argP = endP + 1;
        while( *argP == ' ' )
        {
            argP++;
        }
    }
    if( argP && (strncmp(argP, "i ", 2) == 0) && ((strcmp(pP, "jmp") == 0) || (strcmp(pP, "jsp") == 0)) )
    {
        snprintf(text + sizeof(text) / 2, sizeof(text) / 2, "%s i", pP);
        iP->opP = treeStrdup(text + sizeof(text) / 2);
        argP += 2;
    }
    else
    {
        iP->opP = treeStrdup(pP);
    }
    iP->argP = ( (argP && *argP)?treeStrdup(argP):NULL );
    iP->infoP = irOpInfo(iP->opP);
    return iP;
}

// Appends a line's entries to a list.
static void
appendText(Insn **firstPP, Insn **lastPP, const char *lineP)
{
Insn *iP;

    for( iP = textEntries(lineP); iP; iP = iP->nextP )
    {
        if( *lastPP )
        {
            (*lastPP)->nextP = iP;
        }
        else
        {
            *firstPP = iP;
        }
        *lastPP = iP;
        if( !iP->nextP )
        {
            break;
        }
    }
}

// Places a function's jump tables, the lines gen.c writes after its frame,
// each a label, then a jmp to each case.
static void
mapTables(const FuncInfo *fnP)
{
const TextLine *lP;
Insn *firstP;
Insn *lastP;

    firstP = NULL;
    lastP = NULL;
    for( lP = fnP->tablesP; lP; lP = lP->nextP )
    {
        appendText(&firstP, &lastP, lP->textP);
    }
    if( firstP )
    {
        mapList(firstP, fnP, bankNumber(fnP->bank));
    }
}

// Places the pointer entry genWritePtrEntries writes for a run-time
// function whose address is taken.
// It moves the arguments from __args to the function's parameters, then
// jumps to the function, its return address kept in the entry's word.
static void
mapPtrEntry(FuncInfo *fnP)
{
char line[512];
const char *entryP;
Insn *firstP;
Insn *lastP;
unsigned addr;
int k;

    entryP = progEntryLabel(fnP);
    firstP = NULL;
    lastP = NULL;
    snprintf(line, sizeof(line), "%s,", entryP);
    appendText(&firstP, &lastP, line);
    if( fnP->paramCount > 0 )
    {
        snprintf(line, sizeof(line), "dac %sr", entryP);
        appendText(&firstP, &lastP, line);
        for( k = 1; k <= fnP->paramCount; k++ )
        {
            if( !genPtrEntryStores(fnP, k) )
            {
                continue;
            }
            if( k == 1 )
            {
                snprintf(line, sizeof(line), "lac __args");
            }
            else
            {
                snprintf(line, sizeof(line), "lac __args+0%o", (unsigned)(k - 1));
            }
            appendText(&firstP, &lastP, line);
            snprintf(line, sizeof(line), "dac %s", layoutParam(fnP, k));
            appendText(&firstP, &lastP, line);
        }
        snprintf(line, sizeof(line), "lac %sr", entryP);
        appendText(&firstP, &lastP, line);
    }
    // A routine with a jda entry is entered after its parameter's word.
    snprintf(line, sizeof(line), "jmp %s%s", fnP->labelP, fnP->jdaEntry?"+01":"");
    appendText(&firstP, &lastP, line);
    if( symFind(entryP, strlen(entryP), gHomeBank, &addr) )
    {
        mapList(firstP, fnP, (int)(addr >> 12));
    }
    else
    {
        mapError("the pointer entry %s is not in am1's table", entryP, 0, 0);
    }
}

// Returns the offset of the first code word of the run-time routine
// labeled labelP, 1 when its first parameter's word is its entry, as
// genJdaEntries writes it, else 0.
static int
codeOffset(const char *labelP)
{
FuncInfo *fnP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->runtimeFileP && fnP->jdaEntry && (strcmp(fnP->labelP, labelP) == 0) )
        {
            return 1;
        }
    }
    return 0;
}

// Puts a handler at every copy of a routine, at its entry.
static void
handlerAt(const char *nameP, int offset, Handler h)
{
ISym *sP;

    for( sP = symFirst(gSymHashPP, nameP, strlen(nameP)); sP; sP = sP->sameP )
    {
        gHandlerAt[(sP->addr + (unsigned)offset) & ADDR_MASK] = (unsigned char)h;
    }
}

// Builds the map of every function's instructions and the modeled
// routines' entries.
// Returns nonzero on any defect, after reporting it.
static int
buildMap(void)
{
FuncInfo *fnP;
ISym *sP;

    gMapErrors = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->addrTaken && fnP->runtimeFileP )
        {
            mapPtrEntry(fnP);
            continue;
        }
        if( !fnP->reachable || !fnP->defP || !fnP->codeP || fnP->dropped )
        {
            continue;
        }
        if( fnP->ovlP || fnP->copied )
        {
            // An overlay's code shares its window's addresses, so reaching
            // it stops the run.
            for( sP = symFirst(gSymHashPP, fnP->labelP, strlen(fnP->labelP)); sP; sP = sP->sameP )
            {
                sP->overlay = 1;
            }
            continue;
        }
        mapList(fnP->codeP, fnP, bankNumber(fnP->bank));
        mapTables(fnP);
    }
    handlerAt("__ldb", 1, H_LDB);
    handlerAt("__stb", 1, H_STB);
    handlerAt("__push", 0, H_PUSH);
    handlerAt("__pop", 0, H_POP);
    handlerAt("__popx", 0, H_POPX);
    handlerAt("__schk", 0, H_SCHK);
    handlerAt("__stag", 0, H_STAG);
    handlerAt("__mcpy", 0, H_MCPY);
    handlerAt("__mclr", 0, H_MCLR);
    handlerAt("c_putchar", codeOffset("c_putchar"), H_PUTCHAR);
    handlerAt("c_console_write", 0, H_CONWRITE);
    handlerAt("c___c1_conrun", 0, H_CONRUN);
    handlerAt("c___c1_getc", 0, H_GETC);
    handlerAt("__fdiv", 0, H_FDIV);
    handlerAt("__fault", 0, H_FAULT);
    handlerAt("c_exit", codeOffset("c_exit"), H_EXIT);
    handlerAt("c_abort", 0, H_ABORT);
    handlerAt("c___c1_heapfault", 0, H_HEAPFAULT);
    if( !wordOf("__stop", &gStopAddr) )
    {
        return 1;
    }
    gHandlerAt[gStopAddr] = H_MAINRET;
    gHandlerAt[(gStopAddr + 1) & ADDR_MASK] = H_ENDDONE;
    // Each #pragma atstart function returns to __atstrt's return word,
    // which is data, never run, so its handler runs the next.
    if( defineOf("C1_ATSTART") )
    {
        handlerAt("__atsrt", 0, H_ATNEXT);
    }
    if( gMapErrors > MAX_REPORTS )
    {
        fprintf(stderr, "c1: -interp: internal error: %d more\n", gMapErrors - MAX_REPORTS);
    }
    return ( gMapErrors > 0 );
}

// The machine.

// Returns the address after a, counting within its bank.
// In extend mode only PC bits 6-17 count (F15D).
static unsigned
nextAddr(unsigned a)
{
    return ( (a & 0170000) | ((a + 1) & 07777) );
}

// Returns what jsp and jda leave in AC.
// That is the overflow flag in bit 0, extend mode in bit 1, the 16-bit
// address in bits 2-17 (F15D, Enter Extend Mode).
static unsigned long
returnWord(unsigned a)
{
    return ( (gOV?SIGN_BIT:0) | EXTEND_BIT | (a & ADDR_MASK) );
}

// Returns the ones' complement sum, the end-around carry added back unless
// the control drops it.
static unsigned long
onesSum(unsigned long a, unsigned long b)
{
unsigned long s;

    s = (a + b);
    if( s > WORD_MASK )
    {
        s = ( gInterpNoCarry?(s & WORD_MASK):((s + 1) & WORD_MASK) );
    }
    return s;
}

// Returns the sum add leaves in AC (F15D, Add).
// A result of minus zero is made plus zero.
// Like-signed operands giving the other sign set the overflow flag.
static unsigned long
doAdd(unsigned long a, unsigned long m)
{
unsigned long r;

    r = onesSum(a, m);
    if( ((a & SIGN_BIT) == (m & SIGN_BIT)) && ((r & SIGN_BIT) != (a & SIGN_BIT)) )
    {
        gOV = 1;
    }
    if( r == WORD_MASK )
    {
        r = 0;
    }
    return r;
}

// Returns the difference sub leaves in AC (F15D, Subtract).
// Unlike-signed operands must leave the original AC's sign, or the
// overflow flag is set.
// Minus zero survives only (-0) - (+0).
static unsigned long
doSub(unsigned long a, unsigned long m)
{
unsigned long r;

    r = onesSum(a, ((~m) & WORD_MASK));
    if( ((a & SIGN_BIT) != (m & SIGN_BIT)) && ((r & SIGN_BIT) != (a & SIGN_BIT)) )
    {
        gOV = 1;
    }
    if( (r == WORD_MASK) && !((a == WORD_MASK) && (m == 0)) )
    {
        r = 0;
    }
    return r;
}

// Returns idx's and isp's one more, with no overflow and -1 becoming plus
// zero (F15D, Index).
static unsigned long
plusOne(unsigned long m)
{
unsigned long r;

    r = onesSum(m, 1);
    if( r == WORD_MASK )
    {
        r = 0;
    }
    return r;
}

// Returns a word's magnitude, 17 bits.
static unsigned long
magnitude(unsigned long w)
{
    return ( (w & SIGN_BIT)?((~w) & 0377777UL):(w & 0377777UL) );
}

// Models mul (F15D, Multiply).
// The 34-bit magnitude goes from AC bit 1 to IO bit 16, the sign in AC bit
// 0 and IO bit 17, a negative product the complement of the whole.
// A zero product is plus zero.
static void
doMul(unsigned long m)
{
unsigned long long p;

    p = ( (unsigned long long)magnitude(gAC) * magnitude(m) );
    if( p == 0 )
    {
        gAC = 0;
        gIO = 0;
        return;
    }
    p = ( p << 1 );
    if( (gAC ^ m) & SIGN_BIT )
    {
        p = ( (~p) & PAIR_MASK );
    }
    gAC = (unsigned long)( (p >> 18) & WORD_MASK );
    gIO = (unsigned long)( p & WORD_MASK );
}

// Models div (F15D, Divide).
// Returns nonzero to skip.
static int
doDiv(unsigned long m)
{
// The dividend is in AC and IO in mul's form, IO bit 17 ignored.
// The quotient goes to AC, the remainder to IO with the dividend's sign,
// a minus zero of either made plus zero, and the next instruction is
// skipped.
// When the high part's magnitude is not below the divisor's, AC and IO
// are left and nothing is skipped.
unsigned long long d;
unsigned long long q;
unsigned long long r;
unsigned long y;
int negative;

    d = ( ((unsigned long long)gAC << 18) | gIO );
    negative = ( (gAC & SIGN_BIT) != 0 );
    if( negative )
    {
        d = ( (~d) & PAIR_MASK );
    }
    d = ( (d >> 1) & ((1ULL << 34) - 1) );
    y = magnitude(m);
    if( (d >> 17) >= y )
    {
        return 0;
    }
    q = ( d / y );
    r = ( d % y );
    gAC = (unsigned long)( (negative != ((m & SIGN_BIT) != 0))?((~q) & WORD_MASK):q );
    gIO = (unsigned long)( negative?((~r) & WORD_MASK):r );
    if( q == 0 )
    {
        gAC = 0;
    }
    if( r == 0 )
    {
        gIO = 0;
    }
    return 1;
}

// Shifts or rotates one place (F15D, Shift Group).
// An arithmetic shift keeps the sign and fills from it.
// The combined registers are AC then IO, IO an 18-bit magnitude extension
// of AC.
static void
shiftOnce(ShiftKind kind)
{
unsigned long long w;
unsigned long long s;
unsigned long sign;

    switch( kind )
    {
    case SH_RAL:
        gAC = ( ((gAC << 1) | (gAC >> 17)) & WORD_MASK );
        break;
    case SH_RAR:
        gAC = ( ((gAC >> 1) | (gAC << 17)) & WORD_MASK );
        break;
    case SH_SAL:
        sign = ( gAC & SIGN_BIT );
        gAC = ( sign | ((gAC << 1) & 0377777UL) | (sign?1UL:0UL) );
        break;
    case SH_SAR:
        sign = ( gAC & SIGN_BIT );
        gAC = ( sign | (sign?0200000UL:0UL) | ((gAC & 0377777UL) >> 1) );
        break;
    case SH_RIL:
        gIO = ( ((gIO << 1) | (gIO >> 17)) & WORD_MASK );
        break;
    case SH_RIR:
        gIO = ( ((gIO >> 1) | (gIO << 17)) & WORD_MASK );
        break;
    case SH_SIL:
        sign = ( gIO & SIGN_BIT );
        gIO = ( sign | ((gIO << 1) & 0377777UL) | (sign?1UL:0UL) );
        break;
    case SH_SIR:
        sign = ( gIO & SIGN_BIT );
        gIO = ( sign | (sign?0200000UL:0UL) | ((gIO & 0377777UL) >> 1) );
        break;
    default:
        w = ( ((unsigned long long)gAC << 18) | gIO );
        s = ( w & PAIR_SIGN );
        switch( kind )
        {
        case SH_RCL:
            w = ( ((w << 1) | (w >> 35)) & PAIR_MASK );
            break;
        case SH_RCR:
            w = ( ((w >> 1) | (w << 35)) & PAIR_MASK );
            break;
        case SH_SCL:
            w = ( s | ((w << 1) & (PAIR_SIGN - 1)) | (s?1ULL:0ULL) );
            break;
        default:
            w = ( s | (s?(PAIR_SIGN >> 1):0ULL) | ((w & (PAIR_SIGN - 1)) >> 1) );
            break;
        }
        gAC = (unsigned long)( (w >> 18) & WORD_MASK );
        gIO = (unsigned long)( w & WORD_MASK );
        break;
    }
}

// Reports.

// Returns the C source line an instruction computes, as "file:line", or ""
// when it has none.
static const char *
whereOf(const XInsn *xP)
{
static char text[600];

    text[0] = '\0';
    if( xP && xP->iP->nodeP && xP->iP->nodeP->loc.fileP )
    {
        snprintf(text, sizeof(text), "%s:%d", xP->iP->nodeP->loc.fileP, xP->iP->nodeP->loc.line);
    }
    return text;
}

// Returns the routine at an address, by its label, or the nearest label
// before it and the words past it, with its run-time file when it has one.
static const char *
routineAt(unsigned a)
{
static char text[700];
const char *fileP;
ISym *sP;
unsigned b;

    for( b = a; ; b-- )
    {
        for( sP = gSymAtPP[b & ADDR_MASK]; sP; sP = sP->atP )
        {
            fileP = runtimeFileOf(sP->nameP);
            if( sP->overlay )
            {
                snprintf(text, sizeof(text), "the overlay function %s", sP->nameP);
            }
            else if( b == a )
            {
                snprintf(text, sizeof(text), "%s%s%s%s", sP->nameP, fileP?" (":"", fileP?fileP:"", fileP?")":"");
            }
            else
            {
                snprintf(text, sizeof(text), "%s+0%o%s%s%s", sP->nameP, a - b, fileP?" (":"", fileP?fileP:"", fileP?")":"");
            }
            return text;
        }
        if( ((b & 07777) == 0) || ((a - b) > 07777) )
        {
            break;
        }
    }
    snprintf(text, sizeof(text), "the word at %06o", a);
    return text;
}

// Stops the run "not modeled", naming what was reached and from where.
static Outcome
notModeled(const char *whatP)
{
const char *fromP;

    fromP = whereOf(gLastP);
    fprintf(stderr, "c1: -interp: not modeled: %s", whatP);
    if( fromP[0] )
    {
        fprintf(stderr, ", reached from %s", fromP);
    }
    if( gLastP && gLastP->fnP )
    {
        fprintf(stderr, "%s %s", fromP[0]?" in":", reached in", gLastP->fnP->nameP);
    }
    fprintf(stderr, ", after %ld steps\n", gSteps);
    return OUT_STOPPED;
}

// Stops the run on a defect of the model or the map.
static Outcome
internalError(const char *whatP, const XInsn *xP)
{
    fprintf(stderr, "c1: -interp: internal error: %s at %06o%s%s, after %ld steps\n", whatP, gPC,
            whereOf(xP)[0]?", ":"", whereOf(xP), gSteps);
    return OUT_STOPPED;
}

// Notes that the program has ended, with its status and how.
static Outcome
ended(void)
{
unsigned statusAddr;
unsigned long status;

    status = 0;
    if( symFind("__status", 8, gHomeBank, &statusAddr) )
    {
        status = gMem[statusAddr];
    }
    fflush(stdout);
    fprintf(stderr, "c1: -interp: ended: %s, status %06lo, after %ld steps\n", gEndHowP, status, gSteps);
    return OUT_ENDED;
}

// The start and the ends.

// Zeroes words [from, to), full addresses.
static void
zeroWords(unsigned long from, unsigned long to)
{
unsigned long a;

    for( a = from; (a & ADDR_MASK) != (to & ADDR_MASK); a++ )
    {
        gMem[a & ADDR_MASK] = 0;
    }
}

// Copies words to [to, end) from from, full addresses.
static void
copyWords(unsigned long from, unsigned long to, unsigned long end)
{
    while( (to & ADDR_MASK) != (end & ADDR_MASK) )
    {
        gMem[to & ADDR_MASK] = gMem[from & ADDR_MASK];
        from++;
        to++;
    }
}

// Clears a start-up word when the program has it.
static void
clearWord(const char *nameP)
{
unsigned a;

    if( symFind(nameP, strlen(nameP), gHomeBank, &a) )
    {
        gMem[a] = 0;
    }
}

// Finds the value of a define naming an address, as am1 reads it in bank 0.
// Returns nonzero with *addrP set when it can be evaluated.
static int
defineAddr(const char *nameP, unsigned *addrP)
{
const char *valueP;
long value;

    valueP = defineOf(nameP);
    if( !valueP || !evalText(valueP, 0, &value) )
    {
        fprintf(stderr, "c1: -interp: internal error: the define %s has no value the model can read\n", nameP);
        return 0;
    }
    *addrP = (unsigned)( value & ADDR_MASK );
    return 1;
}

// Finds the value of a define used as a constant word, as am1 assembles it
// in a literal, all 18 bits, not an address's 16.
// Returns nonzero with *wordP set when it can be evaluated.
static int
defineWord(const char *nameP, unsigned long *wordP)
{
const char *valueP;
long value;

    // C1_STEND is the word after the stack's last, 0200000 when the stack
    // ends at the top of bank 017, which as an address would be 0.
    valueP = defineOf(nameP);
    if( !valueP || !evalText(valueP, 0, &value) )
    {
        fprintf(stderr, "c1: -interp: internal error: the define %s has no value the model can read\n", nameP);
        return 0;
    }
    *wordP = wordOfValue(value);
    return 1;
}

static Outcome atStartNext(void);

// Models crt0.am1's start-up before main, then calls main by jsp, its
// return modeled at __stop.
// Under C1_ATSTART the #pragma atstart functions are called first.
// Returns nonzero when the program's words are missing, after reporting it.
static int
startUp(void)
{
unsigned a;
unsigned b;
unsigned c;
unsigned tableAddr;
unsigned mainAddr;
unsigned long consWord;

    // The start-up sets the console, the drivers' words, the runs zeroed
    // and, under -restartable, copied back, and the recursion stack's
    // pointer.
    gAC = 0;
    gIO = 0;
    gOV = 0;
    gClosing = 0;
    if( defineOf("C1_CONSOLE") )
    {
        // The sense switches are all off, so -console auto chooses DCS2.
        consWord = 0;
        if( defineOf("C1_CONS_TTY") )
        {
            consWord = 1;
        }
        if( defineOf("C1_CONS_DCS") || defineOf("C1_CONS_AUTO") )
        {
            consWord = 2;
        }
        if( !wordOf("__cons", &a) )
        {
            return 1;
        }
        gMem[a] = consWord;
        clearWord("__pccase");
    }
    if( defineOf("C1_DCS") )
    {
        clearWord("__dcsst");
    }
    if( defineOf("C1_DCSIO") )
    {
        clearWord("__dcsrsd");
    }
    if( defineOf("C1_PTRIO") )
    {
        clearWord("__prpend");
    }
    // The start-up sets the standard streams' descriptors, which freopen
    // may have moved, back to 1 and 2.
    if( defineOf("C1_STDOUT") )
    {
        if( !defineAddr("C1_STDOUT", &a) )
        {
            return 1;
        }
        gMem[a] = 1;
    }
    if( defineOf("C1_STDERR") )
    {
        if( !defineAddr("C1_STDERR", &a) )
        {
            return 1;
        }
        gMem[a] = 2;
    }
    if( defineOf("C1_RUNS") )
    {
        if( defineOf("C1_RESTART") )
        {
            if( !wordOf("__rruns", &tableAddr) )
            {
                return 1;
            }
            for( ; gMem[tableAddr]; tableAddr += 3 )
            {
                a = (unsigned)gMem[tableAddr];
                b = (unsigned)gMem[(tableAddr + 1) & ADDR_MASK];
                c = (unsigned)gMem[(tableAddr + 2) & ADDR_MASK];
                copyWords(a, b, c);
            }
        }
        if( !wordOf("__zruns", &tableAddr) )
        {
            return 1;
        }
        for( ; gMem[tableAddr]; tableAddr += 2 )
        {
            zeroWords(gMem[tableAddr], gMem[(tableAddr + 1) & ADDR_MASK]);
        }
    }
    else
    {
        if( defineOf("C1_RESTART") )
        {
            if( !wordOf("__icopy", &a) || !wordOf("__idata", &b) || !wordOf("__eidata", &c) )
            {
                return 1;
            }
            copyWords(a, b, c);
        }
        if( !wordOf("__bss", &a) || !wordOf("__ebss", &b) )
        {
            return 1;
        }
        zeroWords(a, b);
    }
    if( defineOf("C1_STACK") )
    {
        if( !defineAddr("C1_STFIRST", &b) || !wordOf("__stp", &a) )
        {
            return 1;
        }
        gMem[a] = b;
    }
    // main with its command line starts at the library's __c1_argsmain,
    // as the start-up code calls it.
    if( defineOf("C1_ARGS") )
    {
        if( !defineAddr("C1_ARGS", &mainAddr) )
        {
            return 1;
        }
    }
    else if( defineOf("C1_FARMAIN") )
    {
        if( !defineAddr("C1_MAIN", &mainAddr) )
        {
            return 1;
        }
    }
    else if( !wordOf("c_main", &mainAddr) )
    {
        return 1;
    }
    // The #pragma atstart functions run first, in order, as __atstrt calls
    // them.
    gMainAddr = mainAddr;
    gAtStartNext = 0;
    if( defineOf("C1_ATSTART") )
    {
        return ( atStartNext() != OUT_GO );
    }
    gAC = returnWord(gStopAddr);
    gPC = mainAddr;
    return 0;
}

// Starts the next #pragma atstart function, returning to __atstrt's return
// word, or main once the last has run.
// Returns OUT_GO, or OUT_STOPPED when a label is not in am1's table.
static Outcome
atStartNext(void)
{
FuncInfo *fnP;
unsigned a;

    if( gAtStartNext >= gProgram.atStartCount )
    {
        gAC = returnWord(gStopAddr);
        gPC = gMainAddr;
        return OUT_GO;
    }
    fnP = gProgram.atStartPP[gAtStartNext++];
    if( !wordOf("__atsrt", &a) )
    {
        return OUT_STOPPED;
    }
    gAC = returnWord(a);
    if( !symFind(fnP->labelP, strlen(fnP->labelP), bankNumber(fnP->bank), &a) )
    {
        fprintf(stderr, "c1: -interp: internal error: the symbol %s is not in am1's table\n", fnP->labelP);
        return OUT_STOPPED;
    }
    gPC = a;
    return OUT_GO;
}

// Begins every end, once __status is set.
// atexitToo is set at main's return and exit.
static Outcome
beginEnd(int atexitToo)
{
unsigned a;

    // atexit's functions run by the library's __c1_atexitrun, then the
    // descriptors are closed by the library's __c1_closeall.
    // The IR runs each, returning to __stop + 1, whose handler goes on to
    // the next.
    // Then come the DCS2 line and the Type 340, which the program never
    // reached if it got here.
    if( atexitToo && defineOf("C1_ATEXIT") )
    {
        if( !defineAddr("C1_ATEXIT", &a) )
        {
            return OUT_STOPPED;
        }
        gAC = returnWord(nextAddr(gStopAddr));
        gPC = a;
        return OUT_GO;
    }
    if( defineOf("C1_CLOSEALL") && !gClosing )
    {
        gClosing = 1;
        if( !defineAddr("C1_CLOSEALL", &a) )
        {
            return OUT_STOPPED;
        }
        gAC = returnWord(nextAddr(gStopAddr));
        gPC = a;
        return OUT_GO;
    }
    gPC = nextAddr(gStopAddr);
    return OUT_GO;
}

// Models the end after the descriptors.
// A DCS2 line the program opened is not modeled.
// __t340end's dla stops a list the model never started.
static Outcome
finishEnd(void)
{
unsigned a;

    if( defineOf("C1_DCS") && symFind("__dcsst", 7, gHomeBank, &a) && gMem[a] )
    {
        return notModeled("__dcsend (dcs.am1), a DCS2 line open at the end");
    }
    return ended();
}

// Writes one character on the console.
// The punch takes its low 8 bits, as in console.am1.
// The typewriter and DCS2 are not modeled.
static Outcome
consoleOut(unsigned long c)
{
unsigned a;
unsigned long cons;

    cons = 0;
    if( defineOf("C1_CONSOLE") )
    {
        if( !wordOf("__cons", &a) )
        {
            return OUT_STOPPED;
        }
        cons = gMem[a];
    }
    if( cons == 1 )
    {
        return notModeled("c_putchar (console.am1) on the typewriter");
    }
    if( cons != 0 )
    {
        return notModeled("c_putchar (console.am1) on DCS2");
    }
    putchar((int)(c & 0377));
    return OUT_GO;
}

// Models console.am1's console_write (stop 0) and __c1_conrun (stop 1).
// Each writes the chars from the byte address in p1P's word, up to the
// count in p2P's, as putchar writes them, stopping before a NUL when stop
// is set.
// AC is the chars taken, 0 for a count of 0 or less.
static Outcome
modelConrun(const char *p1P, const char *p2P, int stop)
{
unsigned a1;
unsigned a2;
unsigned long ret;
unsigned long b;
unsigned long n;
unsigned long w;
unsigned long c;
unsigned long taken;
Outcome r;

    ret = gAC;
    if( !wordOf(p1P, &a1) || !wordOf(p2P, &a2) )
    {
        return OUT_STOPPED;
    }
    b = gMem[a1];
    n = ( (gMem[a2] & SIGN_BIT)?0:gMem[a2] );
    for( taken = 0; taken < n; taken++ )
    {
        w = gMem[((b + taken) >> 1) & ADDR_MASK];
        c = ( ((b + taken) & 1)?(w & 0777):((w >> 9) & 0777) );
        if( (c == 0) && stop )
        {
            break;
        }
        if( (r = consoleOut(c)) != OUT_GO )
        {
            return r;
        }
    }
    gAC = taken;
    gPC = (unsigned)( ret & ADDR_MASK );
    return OUT_GO;
}

// Models fault.am1, "\nfault N at AAAAAA\n" on the console, AAAAAA the word
// two before __fltpc's address, then the end, as main's.
static Outcome
fault(unsigned long code)
{
static const char msgText[] = "\nfault ";
static const char atText[] = " at ";
static char howText[64];
unsigned long v;
unsigned a;
Outcome r;
int i;

    if( !wordOf("__fltpc", &a) )
    {
        return OUT_STOPPED;
    }
    v = doSub((gMem[a] & ADDR_MASK), 2);
    for( i = 0; msgText[i]; i++ )
    {
        if( (r = consoleOut((unsigned char)msgText[i])) != OUT_GO )
        {
            return r;
        }
    }
    if( (r = consoleOut((code + '0') & WORD_MASK)) != OUT_GO )
    {
        return r;
    }
    for( i = 0; atText[i]; i++ )
    {
        if( (r = consoleOut((unsigned char)atText[i])) != OUT_GO )
        {
            return r;
        }
    }
    for( i = 5; i >= 0; i-- )
    {
        if( (r = consoleOut('0' + ((v >> (3 * i)) & 07))) != OUT_GO )
        {
            return r;
        }
    }
    if( (r = consoleOut('\n')) != OUT_GO )
    {
        return r;
    }
    snprintf(howText, sizeof(howText), "fault %lu at %06lo", code, v);
    gEndHowP = howText;
    return beginEnd(0);
}

// The modeled routines.

// Returns the word of a name in the routine's bank, which holds a copy of
// bytes.am1.
static unsigned long *
bankWord(const char *nameP, unsigned entry)
{
unsigned a;

    if( !symFind(nameP, strlen(nameP), (int)(entry >> 12), &a) )
    {
        return NULL;
    }
    return &gMem[a];
}

// Models __ldb, which by jda loads the char at the byte address deposited
// in __ldb, the high half for an even address.
// It leaves the word address in __ldb itself, and IO as rcr 1s leaves it,
// the half in its sign.
static Outcome
modelLdb(unsigned entry)
{
unsigned long b;
unsigned long w;
unsigned long *rP;
unsigned long *wP;

    wP = &gMem[(entry - 1) & ADDR_MASK];
    b = *wP;
    rP = bankWord("__ldbr", entry);
    if( !rP )
    {
        return internalError("__ldb without its words", NULL);
    }
    *rP = gAC;
    *wP = ( b >> 1 );
    gIO = ( (b & 1)?SIGN_BIT:0 );
    w = gMem[*wP & ADDR_MASK];
    if( !(b & 1) )
    {
        w = ( ((w >> 9) | (w << 9)) & WORD_MASK );
    }
    gAC = ( w & 0777 );
    gPC = (unsigned)( *rP & ADDR_MASK );
    return OUT_GO;
}

// Models __stb, which by jda stores the char deposited in __stb into the
// half the byte address in IO names, the other half kept.
// It leaves AC the char, IO as rcr 1s leaves it.
static Outcome
modelStb(unsigned entry)
{
unsigned long c;
unsigned long w;
unsigned long *rP;
unsigned long *wP;
unsigned long b;

    // The word is formed as bytes.am1 forms it, for the high half its
    // halves swapped, the low half masked off and the char or'ed in,
    // swapped back.
    c = gMem[(entry - 1) & ADDR_MASK];
    rP = bankWord("__stbr", entry);
    wP = bankWord("__stbw", entry);
    if( !rP || !wP )
    {
        return internalError("__stb without its words", NULL);
    }
    *rP = gAC;
    b = gIO;
    *wP = ( b >> 1 );
    gIO = ( (b & 1)?SIGN_BIT:0 );
    w = gMem[*wP & ADDR_MASK];
    if( !(b & 1) )
    {
        w = ( ((w >> 9) | (w << 9)) & WORD_MASK );
    }
    w = ( (w & 0777000UL) | c );
    if( !(b & 1) )
    {
        w = ( ((w >> 9) | (w << 9)) & WORD_MASK );
    }
    gMem[*wP & ADDR_MASK] = w;
    gAC = c;
    gPC = (unsigned)( *rP & ADDR_MASK );
    return OUT_GO;
}

// Copies words, a negated count of them run by isp until it reaches plus
// zero, so at least one, as the run-time's loops do.
static void
copyCounted(unsigned long *fromP, unsigned long *toP, unsigned long *countP)
{
    do
    {
        gMem[*toP & ADDR_MASK] = gMem[*fromP & ADDR_MASK];
        *fromP = plusOne(*fromP);
        *toP = plusOne(*toP);
        *countP = plusOne(*countP);
    } while( *countP & SIGN_BIT );
}

// Models __push, which by jsp, with the run's full address and minus its
// count after the call, puts the words onto the stack at __stp.
// Under -stackcheck a run that does not fit below C1_STEND faults with code
// 2 at the jsp.
static Outcome
modelPush(void)
{
unsigned stp;
unsigned sret;
unsigned sfrom;
unsigned scnt;
unsigned fltpc;
unsigned long stend;
unsigned long ret;
unsigned long first;
unsigned long count;
int tagged;

    if( !wordOf("__stp", &stp) || !wordOf("__sret", &sret) || !wordOf("__sfrom", &sfrom) || !wordOf("__scnt", &scnt) )
    {
        return OUT_STOPPED;
    }
    // In a program that reaches longjmp, under C1_LONGJMP, the two words
    // follow the run as its tag, and the check counts them.
    tagged = ( defineOf("C1_LONGJMP") != NULL );
    ret = ( gAC & ADDR_MASK );
    gMem[sfrom] = gMem[ret];
    gMem[scnt] = gMem[nextAddr((unsigned)ret)];
    gMem[sret] = nextAddr(nextAddr((unsigned)ret));
    first = gMem[sfrom];
    count = gMem[scnt];
    if( defineOf("C1_STACKCHECK") )
    {
        if( !defineWord("C1_STEND", &stend) )
        {
            return OUT_STOPPED;
        }
        if( tagged )
        {
            stend = doSub(stend, 2);
        }
        gAC = doSub(doAdd(stend, gMem[scnt]), gMem[stp]);
        if( gAC & SIGN_BIT )
        {
            if( !wordOf("__fltpc", &fltpc) )
            {
                return OUT_STOPPED;
            }
            gMem[fltpc] = doSub(gMem[sret], 1);
            return fault(2);
        }
    }
    copyCounted(&gMem[sfrom], &gMem[stp], &gMem[scnt]);
    gAC = gMem[scnt];
    if( tagged )
    {
        gMem[gMem[stp] & ADDR_MASK] = first;
        gMem[stp] = plusOne(gMem[stp]);
        gMem[gMem[stp] & ADDR_MASK] = count;
        gMem[stp] = plusOne(gMem[stp]);
        gAC = gMem[stp];
    }
    gPC = (unsigned)( gMem[sret] & ADDR_MASK );
    return OUT_GO;
}

// Models __schk, which by jsp, under -stackcheck, once an activation
// block's reservation has moved __stp, faults with code 2 at the jsp for a
// stack past C1_STEND, __fltpc one past its return address.
// Otherwise it returns, with AC not preserved.
static Outcome
modelSchk(void)
{
unsigned stp;
unsigned fltpc;
unsigned long stend;
unsigned long ret;

    if( !wordOf("__stp", &stp) || !defineWord("C1_STEND", &stend) )
    {
        return OUT_STOPPED;
    }
    // Under C1_LONGJMP a word is left for the block's tag, which the
    // reservation writes after the check.
    if( defineOf("C1_LONGJMP") )
    {
        stend = doSub(stend, 1);
    }
    ret = ( gAC & ADDR_MASK );
    gAC = doSub(stend, gMem[stp]);
    if( gAC & SIGN_BIT )
    {
        if( !wordOf("__fltpc", &fltpc) )
        {
            return OUT_STOPPED;
        }
        gMem[fltpc] = ( (ret + 1) & WORD_MASK );
        return fault(2);
    }
    gPC = (unsigned)ret;
    return OUT_GO;
}

// Models __stag, which by jsp, in a program that reaches longjmp, once an
// activation block's reservation has moved __stp, stores the block's count
// of words, which follows the call, at __stp as the block's tag.
// Notes:
// - __stp moves past the tag, and the return is past the word.
// - AC is not preserved.
static Outcome
modelStag(void)
{
unsigned stp;
unsigned sret;
unsigned long ret;

    if( !wordOf("__stp", &stp) || !wordOf("__sret", &sret) )
    {
        return OUT_STOPPED;
    }
    ret = ( gAC & ADDR_MASK );
    gMem[gMem[stp] & ADDR_MASK] = gMem[ret];
    gMem[stp] = plusOne(gMem[stp]);
    gMem[sret] = nextAddr((unsigned)ret);
    gAC = gMem[sret];
    gPC = (unsigned)( gMem[sret] & ADDR_MASK );
    return OUT_GO;
}

// Models __pop and __popx, which by jsp drop words first, __popx's extra
// word or under C1_LONGJMP __pop's two tag words, then restore the run from
// the top of the stack, AC from __sac.
static Outcome
modelPop(int extra)
{
unsigned stp;
unsigned sret;
unsigned sfrom;
unsigned sto;
unsigned scnt;
unsigned sdrop;
unsigned sac;
unsigned long ret;

    if( !wordOf("__stp", &stp) || !wordOf("__sret", &sret) || !wordOf("__sfrom", &sfrom) || !wordOf("__sto", &sto)
        || !wordOf("__scnt", &scnt) || !wordOf("__sdrop", &sdrop) || !wordOf("__sac", &sac) )
    {
        return OUT_STOPPED;
    }
    ret = ( gAC & ADDR_MASK );
    gMem[sdrop] = ( defineOf("C1_LONGJMP")?(WORD_MASK - 2):0 );
    if( extra )
    {
        gMem[sdrop] = gMem[ret];
        ret = nextAddr((unsigned)ret);
    }
    gMem[sto] = gMem[ret];
    ret = nextAddr((unsigned)ret);
    gMem[scnt] = gMem[ret];
    ret = nextAddr((unsigned)ret);
    gMem[sret] = ret;
    gMem[stp] = doAdd(doAdd(gMem[stp], gMem[sdrop]), gMem[scnt]);
    gMem[sfrom] = gMem[stp];
    copyCounted(&gMem[sfrom], &gMem[sto], &gMem[scnt]);
    gAC = gMem[sac];
    gPC = (unsigned)( ret & ADDR_MASK );
    return OUT_GO;
}

// Models __mcpy and __mclr, which by jsp copy a block from __mcs, or zero
// it, at __mcd, minus its count in __mcn, leaving both past the blocks.
static Outcome
modelBlock(int clear)
{
unsigned mcs;
unsigned mcd;
unsigned mcn;
unsigned long ret;

    if( !wordOf("__mcs", &mcs) || !wordOf("__mcd", &mcd) || !wordOf("__mcn", &mcn) )
    {
        return OUT_STOPPED;
    }
    ret = gAC;
    do
    {
        gMem[gMem[mcd] & ADDR_MASK] = ( clear?0:gMem[gMem[mcs] & ADDR_MASK] );
        if( !clear )
        {
            gMem[mcs] = plusOne(gMem[mcs]);
        }
        gMem[mcd] = plusOne(gMem[mcd]);
        gMem[mcn] = plusOne(gMem[mcn]);
    } while( gMem[mcn] & SIGN_BIT );
    gAC = gMem[mcn];
    gPC = (unsigned)( ret & ADDR_MASK );
    return OUT_GO;
}

// Runs the modeled routine entered at the PC.
static Outcome
runHandler(Handler h)
{
unsigned a;
unsigned long ret;
Outcome r;

    switch( h )
    {
    case H_LDB:
        return modelLdb(gPC);
    case H_STB:
        return modelStb(gPC);
    case H_PUSH:
        return modelPush();
    case H_SCHK:
        return modelSchk();
    case H_STAG:
        return modelStag();
    case H_POP:
        return modelPop(0);
    case H_POPX:
        return modelPop(1);
    case H_MCPY:
        return modelBlock(0);
    case H_MCLR:
        return modelBlock(1);
    case H_PUTCHAR:
        ret = gAC;
        if( !wordOf("__putchar_p1", &a) )
        {
            return OUT_STOPPED;
        }
        if( (r = consoleOut(gMem[a])) != OUT_GO )
        {
            return r;
        }
        gAC = gMem[a];
        gIO = gMem[a];
        gPC = (unsigned)( ret & ADDR_MASK );
        return OUT_GO;
    case H_CONWRITE:
        return modelConrun("__console_write_p1", "__console_write_p2", 0);
    case H_CONRUN:
        return modelConrun("____c1_conrun_p1", "____c1_conrun_p2", 1);
    case H_GETC:
        if( !wordOf("__cons", &a) )
        {
            return OUT_STOPPED;
        }
        if( gMem[a] != 0 )
        {
            return notModeled("__c1_getc (console.am1) on the typewriter or DCS2");
        }
        // The punch has no input, so EOF.
        gPC = (unsigned)( gAC & ADDR_MASK );
        gAC = ( (~1UL) & WORD_MASK );
        return OUT_GO;
    case H_FDIV:
        // With signals a division by zero raises SIGFPE by signal.am1,
        // whose handler the model does not run.
        if( defineOf("C1_SIGNAL") )
        {
            return notModeled("SIGFPE's dispatch (signal.am1)");
        }
        if( !wordOf("__fltpc", &a) )
        {
            return OUT_STOPPED;
        }
        gMem[a] = gAC;
        return fault(1);
    case H_FAULT:
        return fault(gAC);
    case H_EXIT:
        if( !wordOf("__exit_p1", &a) )
        {
            return OUT_STOPPED;
        }
        ret = gMem[a];
        if( !wordOf("__status", &a) )
        {
            return OUT_STOPPED;
        }
        gMem[a] = ret;
        gEndHowP = "exit";
        return beginEnd(1);
    case H_ABORT:
        // fault.am1's c_abort sets __fltpc one past the return address, so
        // the fault names the call's jsp.
        // With signals SIGABRT's dispatch in signal.am1 comes first, which
        // the model does not run.
        if( defineOf("C1_SIGNAL") )
        {
            return notModeled("SIGABRT's dispatch (signal.am1)");
        }
        if( !wordOf("__fltpc", &a) )
        {
            return OUT_STOPPED;
        }
        gMem[a] = ( (gAC + 1) & WORD_MASK );
        return fault(6);
    case H_HEAPFAULT:
        // fault.am1's __c1_heapfault sets __fltpc one past the address
        // given, the program's call's return address, so the fault names it.
        if( !wordOf("____c1_heapfault_p1", &a) )
        {
            return OUT_STOPPED;
        }
        ret = gMem[a];
        if( !wordOf("__fltpc", &a) )
        {
            return OUT_STOPPED;
        }
        gMem[a] = ( (ret + 1) & WORD_MASK );
        return fault(7);
    case H_MAINRET:
        if( !wordOf("__status", &a) )
        {
            return OUT_STOPPED;
        }
        gMem[a] = gAC;
        gEndHowP = "main returned";
        return beginEnd(1);
    case H_ATNEXT:
        return atStartNext();
    case H_ENDDONE:
        // Back from atexit's functions or from closing the descriptors.
        if( defineOf("C1_CLOSEALL") && !gClosing )
        {
            return beginEnd(0);
        }
        return finishEnd();
    default:
        break;
    }
    return internalError("an unknown handler", NULL);
}

// The instructions.

// Returns the address a memory reference names, direct, or through the
// word, a pool word's value being its address.
// Pool literals read as their value.
static unsigned
operandAddr(const XInsn *xP)
{
    if( xP->ind )
    {
        if( xP->pool )
        {
            return (unsigned)( (unsigned long)xP->val & ADDR_MASK );
        }
        return (unsigned)( gMem[(unsigned long)xP->val & ADDR_MASK] & ADDR_MASK );
    }
    return (unsigned)( (unsigned long)xP->val & ADDR_MASK );
}

// Returns the word a memory reference reads.
static unsigned long
readOperand(const XInsn *xP)
{
    if( xP->pool && !xP->ind )
    {
        return wordOfValue(xP->val);
    }
    return gMem[operandAddr(xP)];
}

// Stores into the word a memory reference names.
// Returns nonzero when it names a pool literal, which compiled code never
// stores into.
static int
writeOperand(const XInsn *xP, unsigned long w)
{
    if( xP->pool && !xP->ind )
    {
        return 1;
    }
    gMem[operandAddr(xP)] = ( w & WORD_MASK );
    return 0;
}

// Runs one instruction.
static Outcome
step(const XInsn *xP)
{
static char text[64];
unsigned next;
unsigned long m;
unsigned long r;
int skip;
int i;

    next = nextAddr(gPC);
    if( xP->bad )
    {
        return internalError("an operand the model cannot evaluate", xP);
    }
    switch( xP->op )
    {
    case X_LAC:
        gAC = readOperand(xP);
        break;
    case X_LIO:
        gIO = readOperand(xP);
        break;
    case X_DAC:
        if( writeOperand(xP, gAC) )
        {
            return internalError("a store into a pool literal", xP);
        }
        break;
    case X_DAP:
    case X_DIP:
        // dap stores AC's bits 6-17, dip its bits 0-5, and the word keeps
        // the rest (F15D).
        m = ( (xP->op == X_DAP)?07777UL:0770000UL );
        if( writeOperand(xP, (gAC & m) | (readOperand(xP) & ~m)) )
        {
            return internalError("a store into a pool literal", xP);
        }
        break;
    case X_DIO:
        if( writeOperand(xP, gIO) )
        {
            return internalError("a store into a pool literal", xP);
        }
        break;
    case X_DZM:
        if( writeOperand(xP, 0) )
        {
            return internalError("a store into a pool literal", xP);
        }
        break;
    case X_ADD:
        gAC = doAdd(gAC, readOperand(xP));
        break;
    case X_SUB:
        gAC = doSub(gAC, readOperand(xP));
        break;
    case X_AND:
        gAC = ( gAC & readOperand(xP) );
        break;
    case X_IOR:
        gAC = ( gAC | readOperand(xP) );
        break;
    case X_XOR:
        gAC = ( gAC ^ readOperand(xP) );
        break;
    case X_IDX:
    case X_ISP:
        r = plusOne(readOperand(xP));
        if( writeOperand(xP, r) )
        {
            return internalError("an index of a pool literal", xP);
        }
        gAC = r;
        if( (xP->op == X_ISP) && !(r & SIGN_BIT) )
        {
            next = nextAddr(next);
        }
        break;
    case X_SAD:
    case X_SAS:
        m = readOperand(xP);
        if( (xP->op == X_SAD)?(gAC != m):(gAC == m) )
        {
            next = nextAddr(next);
        }
        break;
    case X_MUL:
        doMul(readOperand(xP));
        break;
    case X_DIV:
        if( doDiv(readOperand(xP)) )
        {
            next = nextAddr(next);
        }
        break;
    case X_LAW:
        if( xP->pool )
        {
            return internalError("a law of a pool literal", xP);
        }
        gAC = ( xP->negImm?((~(unsigned long)xP->val) & WORD_MASK):wordOfValue(xP->val) );
        break;
    case X_JMP:
        next = ( xP->ind?operandAddr(xP):(unsigned)((unsigned long)xP->val & ADDR_MASK) );
        break;
    case X_JSP:
        gAC = returnWord(next);
        next = ( xP->ind?operandAddr(xP):(unsigned)((unsigned long)xP->val & ADDR_MASK) );
        break;
    case X_JDA:
        if( xP->ind || xP->pool )
        {
            return internalError("a jda through a word", xP);
        }
        gMem[(unsigned long)xP->val & ADDR_MASK] = gAC;
        gAC = returnWord(next);
        next = nextAddr((unsigned)((unsigned long)xP->val & ADDR_MASK));
        break;
    case X_CLA:
        gAC = 0;
        break;
    case X_CLI:
        gIO = 0;
        break;
    case X_CMA:
        gAC = ( (~gAC) & WORD_MASK );
        break;
    case X_CLC:
        gAC = WORD_MASK;
        break;
    case X_NOP:
        break;
    case X_LAI:
        gAC = gIO;
        break;
    case X_LIA:
        gIO = gAC;
        break;
    case X_HLT:
        gEndHowP = "a halt in the program's code";
        gPC = next;
        return ended();
    case X_SKIP:
        skip = 0;
        if( (xP->skipBits & SK_ZERO_AC) && (gAC == 0) )
        {
            skip = 1;
        }
        if( (xP->skipBits & SK_PLUS_AC) && !(gAC & SIGN_BIT) )
        {
            skip = 1;
        }
        if( (xP->skipBits & SK_MINUS_AC) && (gAC & SIGN_BIT) )
        {
            skip = 1;
        }
        if( (xP->skipBits & SK_PLUS_IO) && !(gIO & SIGN_BIT) )
        {
            skip = 1;
        }
        if( xP->skipBits & SK_ZERO_OV )
        {
            // szo clears the flag it tests (F15D, Skip on Zero Overflow).
            if( !gOV )
            {
                skip = 1;
            }
            gOV = 0;
        }
        if( skip != xP->invert )
        {
            next = nextAddr(next);
        }
        break;
    case X_SHIFT:
        for( i = 0; i < xP->count; i++ )
        {
            shiftOnce(xP->shift);
        }
        break;
    case X_DATA:
        return notModeled("a word of data run as an instruction");
    case X_ASM:
        return notModeled("__asm");
    case X_OVCALL:
        return notModeled("an overlay call");
    case X_IOT:
        snprintf(text, sizeof(text), "the IOT %s", xP->nameP);
        return notModeled(text);
    default:
        snprintf(text, sizeof(text), "the instruction %s", xP->nameP);
        return notModeled(text);
    }
    gPC = next;
    return OUT_GO;
}

// Runs the program, its start-up, main and an end.
// Returns INTERP_ENDED when the program ends, or INTERP_STOPPED, reported,
// when it stops not modeled, at the step limit or on an internal error.
int
interpRun(const char *lstPathP, const char *symPathP, const char *am1PathP, const char *runtimeDirP)
{
const XInsn *xP;
Outcome r;
Handler h;

    // The listing's words, am1's symbols and the header's defines are read,
    // and the map is built and checked, before the start-up.
    memset(gMem, 0, sizeof(gMem));
    memset(gCodePP, 0, sizeof(gCodePP));
    memset(gHandlerAt, 0, sizeof(gHandlerAt));
    if( readListing(lstPathP) || readSymbols(symPathP) || readDefines(am1PathP) )
    {
        return INTERP_STOPPED;
    }
    readRuntimeLabels(runtimeDirP);
    if( buildMap() || startUp() )
    {
        return INTERP_STOPPED;
    }
    gSteps = 0;
    gLastP = NULL;
    gEndHowP = "";
    for( ;; )
    {
        if( gSteps >= gInterpSteps )
        {
            fflush(stdout);
            fprintf(stderr, "c1: -interp: the step limit, %ld steps, reached at %06o in %s\n", gInterpSteps, gPC,
                    gCodePP[gPC]?gCodePP[gPC]->fnP->nameP:routineAt(gPC));
            return INTERP_STOPPED;
        }
        gSteps++;
        xP = gCodePP[gPC];
        if( xP )
        {
            gLastP = xP;
            r = step(xP);
        }
        else if( (h = (Handler)gHandlerAt[gPC]) != H_NONE )
        {
            r = runHandler(h);
        }
        else
        {
            r = notModeled(routineAt(gPC));
        }
        if( r == OUT_ENDED )
        {
            return INTERP_ENDED;
        }
        if( r == OUT_STOPPED )
        {
            fflush(stdout);
            return INTERP_STOPPED;
        }
    }
}
