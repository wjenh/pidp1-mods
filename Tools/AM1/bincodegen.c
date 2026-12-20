/*
 * Process a parse tree to generate a loadable binary tape image.
 * Check for memory overwrites also.
*/
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "am1.h"
#include "y.tab.h"
#include "font5x7.h"
#include "xldr.h"
#include "type340chars.h"

#define BUFSIZE     4096
#define ENDLOADER   0400000
#define STPLOADER   0600000

#define DIO         0320000
#define JMP         0600000

// A buffer for building output words
typedef struct
{
    int startAddr;
    int count;
    uint32_t buffer[BUFSIZE];
} Buffer, *BufferP;

#define bufferCount(bufP)    (bufP->count)

static Buffer outBuf;
static BufferP outBufP = &outBuf;

static int cur_pc;
static int cur_bank;

extern int lineno;      // used by verror() for a line number
extern bool sawBank;
extern bool noRim;
extern bool noMemFatal;
extern bool keepMinusZero;
extern BankContextP banksP;
extern WindowP windowsP;
extern Word *ovTableWordsP;

extern int evalExpr(PNodeP);
extern int onesComplAdj(int);
extern int twosComplAdj(int);
extern void leave(int);
extern void vwarn(int errtype, const char *msgP, ...);

static void initBuffer(BufferP bufP, int startAddr);
static void putBuffer(FILE *outfP, BufferP bufP, uint32_t word);
static void flushBuffer(FILE *outfP, BufferP bufP);

static void writeWord(FILE *, uint32_t);
static void writeLabel(FILE *, char *);
static void writeRIM(FILE *, uint32_t addr, uint32_t instr);
static void writeLoader(FILE *, bool);
static void writeLoaderBlock(FILE *fP, BufferP bufP);
static void writeBlankTape(FILE *fP, int count);

static int canReduce(PNodeP);
static int reduceOperand(PNodeP);
static void adjustPC(int);

static void writeStatements(FILE *, PNodeP);
static void markWindows(void);
static void refuseWindowWords(int lineNo, int count);
static void markWord(int lineNo, const char *whatP);
static void writeVars(FILE *outfP, PNodeListP listP, int lineNo);
static void writeConstants(FILE *outfP, SymNodeP nodeP, int lineNo);
static bool writeText(FILE *outfP, FlexText flexText);
static bool writeAscii(FILE *outfP, char *strP);
static bool setBit(uint64_t map[], int addr);
static bool setBits(uint64_t map[], int addr, int count);

void verror(char *msgP, ...);

// This is a bitmap for tracking used memory locations.
// Each bit represents one word in memory, and each entry holds 64 of them.
uint64_t memMap[((MAXBANK + 1) * BANKSIZE) / 64];

// Walk a tree and emit a binary tape image
int
binCodegen(FILE *outfP, PNodeP rootP)
{
    // The root is a HEADER.
    // The root lhs is the program body, the rhs the START at the end of the program.

    // First, put out the leader
    // DEC standard was apparently 2 feet(!) of blank tape.
    // Let's not get carried away.
    writeBlankTape(outfP, 5);
    writeLabel(outfP, rootP->value.strP);
    writeBlankTape(outfP, 5);
    // Next, put out our loader.
    if( !noRim )
    {
        writeLoader(outfP, sawBank);
        writeBlankTape(outfP, 2);
    }
    writeLabel(outfP, AM1SHORTVERSION);
    writeBlankTape(outfP, 2);
    writeLabel(outfP, "wje");       // for posterity. :)
    writeBlankTape(outfP, 2);
    // Emit the code
    writeStatements(outfP, rootP->leftP);
    // Finish up
    flushBuffer(outfP, outBufP);
    if( rootP->rightP->type == START )
    {
        writeWord(outfP, ENDLOADER | rootP->rightP->value.ival);
    }
    else
    {
        writeWord(outfP, STPLOADER);     // stop instead of start
    }
    writeBlankTape(outfP, 2);
    writeLabel(outfP, "DONE");

    return(1);
}

static void
writeStatements(FILE *outfP, PNodeP nodeP)
{
int i, j;
PNodeP wordP;

    cur_pc = 4;                 // the macro1 default
    initBuffer(outBufP, cur_pc);
    markWindows();

    while( nodeP )
    {
        // An overlay's words are not the root's: they go to the drum, never
        // onto this tape, and its pc is the window's, not the root's.
        if( nodeP->overlay )
        {
            nodeP = nodeP->leftP;
            continue;
        }

        switch( nodeP->type )
        {
        case COMMENT:           // none of these emit code or change any state
        case TERMINATOR:
            break;

        case ORIGIN:
            // An origin emits no word of its own; "101/ cla" arrives as an
            // ORIGIN followed by its own EXPR.
            cur_pc =  nodeP->value.ival & ADDRMASK;
            flushBuffer(outfP, outBufP);
            initBuffer(outBufP, cur_pc);
            break;

        case EXPR:
            if( canReduce(nodeP->rightP) )
            {
                i = reduceOperand(nodeP->rightP);
                nodeP->value2.ival = i;     // save for listing
                markWord(nodeP->lineNo, "");
                putBuffer(outfP, outBufP, i);
                adjustPC(1);
            }
            break;

        case LOCATION:
        case LCLLOCATION:
            if( canReduce(nodeP->rightP) )
            {
                // Normal case: a single-word instruction or expression follows
                // the label on the same line (e.g. "foo, jmp bar").
                // Checked for an overwrite like an unlabeled word.
                i = reduceOperand(nodeP->rightP);
                nodeP->value2.ival = i;     // save for listing
                markWord(nodeP->lineNo, "");
                putBuffer(outfP, outBufP, i);
                adjustPC(1);
            }
            else if( nodeP->rightP )
            {
                // Text-directive case: labelTrailer matched a TEXT, ASCII, or
                // TYPE340 directive on the same line as the label
                // (e.g. "msg, text \"hello\"").  The write functions advance
                // cur_pc themselves for the full string length; no adjustPC()
                // call is needed here.
                switch( nodeP->rightP->type )
                {
                case TEXT:
                case TYPE340:
                    if( !writeText(outfP, nodeP->rightP->value.flexText) )
                    {
                        refuseWindowWords(nodeP->rightP->lineNo, 1);
                        lineno = nodeP->rightP->lineNo;
                        verror("Already used memory address 0%04o would be overwritten.", cur_pc);
                    }
                    break;

                case ASCII:
                    if( !writeAscii(outfP, nodeP->rightP->value.strP) )
                    {
                        refuseWindowWords(nodeP->rightP->lineNo, 1);
                        lineno = nodeP->rightP->lineNo;
                        verror("Already used memory address 0%04o would be overwritten.", cur_pc);
                    }
                    break;

                default:
                    // canReduce returned 0 for something other than a text type
                    // (e.g. a pure-directive expression like local/endloc).
                    // Nothing to emit.
                    break;
                }
            }
            break;

        case VARS:
            writeVars(outfP, (PNodeListP)(nodeP->value.ptr), nodeP->lineNo);
            break;

        case CONSTANTS:
            writeConstants(outfP, nodeP->value.symP, nodeP->lineNo);
            break;

        case TEXT:
            if( !writeText(outfP, nodeP->value.flexText) )
            {
                refuseWindowWords(nodeP->lineNo, 1);
                lineno = nodeP->lineNo;
                verror("Already used memory address 0%04o would be overwritten by text.", cur_pc);
            }
            break;

        case TYPE340:
            if( !writeText(outfP, nodeP->value.flexText) )
            {
                refuseWindowWords(nodeP->lineNo, 1);
                lineno = nodeP->lineNo;
                verror("Already used memory address 0%04o would be overwritten by type340.", cur_pc);
            }
            break;

        case ASCII:
            if( !writeAscii(outfP, nodeP->value.strP) )
            {
                refuseWindowWords(nodeP->lineNo, 1);
                lineno = nodeP->lineNo;
                verror("Already used memory address 0%04o would be overwritten by ascii.", cur_pc);
            }
            break;

        case BANK:
            cur_bank = nodeP->value.ival;
            cur_pc = nodeP->value2.ival & ADDRMASK;
            flushBuffer(outfP, outBufP);
            initBuffer(outBufP, (cur_bank << 12) | cur_pc);
            break;

        case OPTIMIZE:
        case ENDOPTIMIZE:
            // An optimizer directive emits no word and moves no pc.
            break;

        case TABLE:
            if( nodeP->rightP )     // has initializer
            {
                j = evalExpr(nodeP->rightP);

                // Each element of an initialized table is marked and checked; a
                // table with no initializer reserves its words through setBits().
                for( i = 0; i < nodeP->value.ival; ++i )
                {
                    markWord(nodeP->lineNo, " by table");
                    putBuffer(outfP, outBufP, j);
                    adjustPC(1);
                }
            }
            else
            {
                flushBuffer(outfP, outBufP);
                if( !setBits(memMap, (cur_bank << 12) | cur_pc, nodeP->value.ival) )
                {
                    refuseWindowWords(nodeP->lineNo, nodeP->value.ival);
                    lineno = nodeP->lineNo;
                    verror("Already used memory address 0%04o would be overwritten by table.", cur_pc);
                }
                adjustPC(nodeP->value.ival);
                initBuffer(outBufP, (cur_bank << 12) | cur_pc);
            }
            break;

        case OVCALL:
            // Its words, each an EXPR node, checked like any other word.
            for( wordP = nodeP->rightP; wordP; wordP = wordP->leftP )
            {
                i = reduceOperand(wordP->rightP);
                wordP->value2.ival = i;     // save for listing
                markWord(nodeP->lineNo, "");
                putBuffer(outfP, outBufP, i);
                adjustPC(1);
            }
            break;

        case OVTABLE:
            // The overlay descriptor table, its words made by ovlcodegen.c,
            // each checked as an initialized table's are.
            for( i = 0; i < nodeP->value.ival; ++i )
            {
                markWord(nodeP->lineNo, " by the overlay table");
                putBuffer(outfP, outBufP, ovTableWordsP[i]);
                adjustPC(1);
            }
            break;

        default:
            // just ignore
            break;
        }

        nodeP = nodeP->leftP;
    }

    // We now have to emit any constants and vars that didn't have an ending constants statement
    for(BankContextP bankP = banksP; bankP; bankP = bankP->nextP)
    {
        if( !bankP->constSymP && !bankP->varNodesP )
        {
            continue;
        }

        // Prepare to write one or both.
        // cur_bank has to be set before initBuffer, it stamps the bank into the block
        // start address. The parser recorded where each block starts, don't use cur_pc,
        // it has already been moved past the variables.
        flushBuffer(outfP, outBufP);
        cur_bank = bankP->bank;
        cur_pc = (bankP->constSymP)?bankP->constPC:bankP->varPC;
        initBuffer(outBufP, cur_pc);

        if( bankP->constSymP )
        {
            writeConstants(outfP, bankP->constSymP, -1);
        }

        if( bankP->varNodesP )
        {
            writeVars(outfP, bankP->varNodesP, -1);
        }
    }
}

// Mark every window's words used before any root word is emitted, so that a root
// word placed in one is found as an overwrite; refuseWindowWords() then tells
// the two apart.
static void
markWindows(void)
{
WindowP winP;

    for( winP = windowsP; winP; winP = winP->nextP )
    {
        setBits(memMap, (winP->bank << 12) | winP->first, (winP->last - winP->first + 1));
    }
}

// Refuse the count root words from the current pc when any falls in a window,
// whose core belongs to its overlays: fatal with or without -M.  Called where
// an overwrite has been found; lineNo is the statement's, or -1 for a pool the
// parser placed at the end of a bank.
static void
refuseWindowWords(int lineNo, int count)
{
int addr;
WindowP winP;

    for( winP = windowsP; winP; winP = winP->nextP )
    {
        if( (winP->bank == cur_bank) && (cur_pc <= winP->last) && (winP->first < (cur_pc + count)) )
        {
            addr = (cur_pc > winP->first)?cur_pc:winP->first;

            if( lineNo >= 0 )
            {
                lineno = lineNo;
            }

            verror("A root word at 0%04o in bank %d would be in window %s, 0%04o-0%04o, "
                "which only its overlays can use.",
                addr, cur_bank, winP->nameP, winP->first, winP->last);
        }
    }
}

// Mark the word about to be emitted at the current pc as used and report an
// overwrite, fatal by default or a warning with -M; the storage directives check
// their own.  A word in a window is fatal either way.  whatP names the kind of
// word (" by table"), or is empty.
static void
markWord(int lineNo, const char *whatP)
{
    if( !setBit(memMap, (cur_bank << 12) | cur_pc) )
    {
        refuseWindowWords(lineNo, 1);
        lineno = lineNo;
        if( noMemFatal )
        {
            vwarn(WARN_MEMORY, "Already used memory address 0%04o would be overwritten%s.", cur_pc, whatP);
        }
        else
        {
            verror("Already used memory address 0%04o would be overwritten%s.", cur_pc, whatP);
        }
    }
}

// some exprs don't emit anything
static int
canReduce(PNodeP nodeP)
{
    if( !nodeP )
    {
        return(0);
    }

    switch( nodeP->type )
    {
    case LOCAL:
    case PRIVATE:
    case ADDLOCAL:
    case ENDLOC:
    case FORCELOC:
    case TERMINATOR:
        return(0);

    // TEXT, ASCII, and TYPE340 nodes carry multi-word string payloads; they
    // cannot be reduced to a single integer value by reduceOperand().  They
    // appear here when labelTrailer matched a text directive on the same line
    // as a label (e.g. "msg, text \"hello\"").  The LOCATION handler below
    // has a separate branch that dispatches them to writeText/writeAscii.
    case TEXT:
    case ASCII:
    case TYPE340:
        return(0);

    case EXPR:
    case SEPARATOR:
        return( canReduce(nodeP->rightP) );

    default:
        return(1);
    }
}

// The real work.
// All values have to be adjusted for 1's cmpl
static int
reduceOperand(PNodeP nodeP)
{
    if( !nodeP )
    {
        return(0);
    }

    if( nodeP->type == DOT )
    {
        return( cur_pc );
    }

    return( evalExpr(nodeP) );
}

// Emit packed ascii, return false if memory overwritten, else true.
static bool
writeAscii(FILE *outfP, char *strP)
{
int i;
int word;

    i = 0;      // 0 is doing high byte, 1 doing low byte

    do
    {
        if( !i )
        {
            word = *strP;
        }
        else
        {
            if( !setBit(memMap, (cur_bank << 12) | cur_pc) )
            {
                return(false);
            }

            word = (word << 9) | *strP;
            putBuffer(outfP, outBufP,  word);
            adjustPC(1);
        }

        i ^= 1;
    }
    while( *strP++ );

    if( i )         // if not zero, we didn't finish writing a full word, do so with low byte 0
    {
        // The NUL-padded last word is checked like the rest of the string.
        if( !setBit(memMap, (cur_bank << 12) | cur_pc) )
        {
            return(false);
        }

        putBuffer(outfP, outBufP, word << 9);
        adjustPC(1);
    }

    return(true);
}

// Emit packed flexo code
static bool
writeText(FILE *outfP, FlexText flexText)
{
int i;
int val;
char *bufP;

    bufP = flexText.bufP;

    for( val = i = 0; i < flexText.nchars; i++ )
    {
        if( i && !(i % 3) )
        {
            if( !setBit(memMap, (cur_bank << 12) | cur_pc) )
            {
                return(false);
            }

            putBuffer(outfP, outBufP, val);
            adjustPC(1);
        }

        val <<= 6;
        val |= *bufP++;
    }

    if( i % 3 )     // had leftovers, finish the word
    {
        if( !setBit(memMap, (cur_bank << 12) | cur_pc) )
        {
            return(false);
        }

        while( i++ % 3 )
        {
            val <<= 6;
        }

        putBuffer(outfP, outBufP, val);
        adjustPC(1);
    }
    else if( (i >= flexText.nchars) && !( i % 3) )
    {
        if( !setBit(memMap, (cur_bank << 12) | cur_pc) )
        {
            return(false);
        }

        putBuffer(outfP, outBufP, val);
        adjustPC(1);
    }

    return(true);
}

// Walk a list of variables, emit the storage.
// If lineNo is -1, this is being called to automatically emit vars that weren't emitted explicitly.
static void
writeVars(FILE *fP, PNodeListP listP, int lineNo)
{
int i;
PNodeP nodeP;

    while( listP )
    {
        nodeP = listP->nodeP;

        if( !setBit(memMap, (cur_bank << 12) | cur_pc) )
        {
            refuseWindowWords(lineNo, 1);

            if( lineNo == -1 )
            {
                verror(
            "Already used memory would be overwritten by automatically emitted variables at memory address 0%04o.\n",
                    cur_pc);
            }
            else
            {
                lineno = lineNo;
                verror("Already used memory would be overwritten by variables at memory address 0%04o.\n",
                    cur_pc);
            }
        }

        i = (nodeP->leftP)?reduceOperand(nodeP->leftP):0;
        putBuffer(fP, outBufP, i);
        adjustPC(1);

        listP = listP->nextP;
    }
}

// Walk a symbol table of constants, emit the values.
// If lineNo is -1, this is being called to automatically emit vars that weren't emitted explicitly.
static void
writeConstants(FILE *fP, SymNodeP symP, int lineNo)
{
    if( !symP )
    {
        return;
    }

    if( !(symP->flags & SYMF_EMITTED) )
    {
        if( !setBit(memMap, (cur_bank << 12) | cur_pc) )
        {
            refuseWindowWords(lineNo, 1);

            if( lineNo == -1 )
            {
                verror(
            "Already used memory would be overwritten by automatically emitted constants at memory address 0%04o.\n",
                    cur_pc);
            }
            else
            {
                lineno = lineNo;
                verror("Already used memory would be overwritten by constants at memory address 0%04o.\n",
                    cur_pc);
            }
        }

        symP->flags |= SYMF_EMITTED;
        putBuffer(fP, outBufP, symP->value2);
        adjustPC(1);
    }

    writeConstants(fP, symP->leftP, lineNo);
    writeConstants(fP, symP->rightP, lineNo);
}

// Add a value to the current pc, mask to 12 bits
void
adjustPC(int incr)
{
    cur_pc += incr;
    if( cur_pc > ADDRMASK )
    {
        cur_pc = 0;
    }
}

// Reset a buffer to empty with a new starting address
static void
initBuffer(
    BufferP bufP,
    int startAddr
    )
{
    bufP->startAddr = (cur_bank << 12) | startAddr;
    bufP->count = 0;
}

// Add a word to the buffer, if full, flush it
static void
putBuffer(
    FILE *fP,
    BufferP bufP,
    uint32_t word
    )
{
    if( bufferCount(bufP) >= BUFSIZE )
    {
        flushBuffer(fP, bufP);
    }

    bufP->buffer[bufP->count++] = word;
}

// Flush a buffer to 'tape, reset the start addr to the current addr + the buffer count
static void
flushBuffer(
    FILE *fP,
    BufferP bufP
    )
{
int i;

    if( (i = bufferCount(bufP)) )
    {
        writeLoaderBlock(fP, bufP);
        bufP->startAddr += bufP->count;
        bufP->count = 0;
    }
}

// write the given number of binary 0s
void
writeBlankTape(
    FILE *fP,
    int count
    )
{
    while( count-- )
    {
        fputc(0, fP);
    }
}

// write a complete loader data block
static void
writeLoaderBlock(
    FILE *fP,
    BufferP bufP
    )
{
int i;

    // The first word is the starting address
    writeWord(fP, bufP->startAddr);
    // Then the ending address + 1
    writeWord(fP, bufP->startAddr + bufP->count);

    // followed by the data words
    for( i = 0; i < bufP->count; )
    {
        writeWord(fP, bufP->buffer[i++]);
    }

    // put in a little break
    writeBlankTape(fP, 2);
}

static void
writeLabel(
    FILE *fP,
    char *labelP
    )
{
int i, idx;
unsigned char ch;

    // Each character uses 5 bytes, each byte one column.
    // Only characters 0x20 (space) and above are expected.
    while( (ch = *labelP++) && (ch != '\n') )
    {
        ch -= 0x20;
        idx = ch * 5;
        for( i = 0; i++ < 5; )
        {
            fputc(Font5x7[idx++], fP);
        }
        // and a bit of space
        fputc(0, fP);
    }
}

// Write out the loader in RIM format.
// If extended memory is not being used, overwrite the first word which is eem with nop.
static void
writeLoader(
    FILE *fP,
    bool sawBank
    )
{
int addr;
int i;

    addr = LDR_START_ADDR;

    if( !sawBank )
    {
        writeRIM(fP, addr++, 0760000);     // nop
        i = 1;
    }
    else
    {
        i = 0;
    }

    while( i < (int)(sizeof(xloader) / sizeof(uint32_t)) )
    {
        writeRIM(fP, addr++, xloader[i++]);     // nop
    }

    // And the terminating JMP
    writeWord(fP, JMP | 07751);
}

static void
writeWord(
    FILE *fP,
    uint32_t word
    )
{
    fputc(((word >> 12) & 077) | 0200, fP);
    fputc(((word >> 6) & 077) | 0200, fP);
    fputc((word & 077) | 0200, fP);
}

static void
writeRIM(
    FILE *fP,
    uint32_t addr,
    uint32_t instr
    )
{
    writeWord(fP, DIO | addr);
    writeWord(fP, instr);
}

// Set the bit in the memory map corresponding to the address passed.
// If it was not already set, return true, else if already set, false.
bool
setBit(uint64_t map[], int addr)
{
int idx;
uint64_t bit;

    idx = addr >> 6;            // each map entry is 64 memory locations
    bit = UINT64_C(1) << (addr & 63);

    if( map[idx] & bit )
    {
        return( false );
    }

    map[idx] |= bit;
    return(true);
}

// Set the bits in the memory map corresponding to the address passed and the number of locations to mark.
// If it was not already set, return true, else if already set, false.
bool
setBits(uint64_t map[], int addr, int count)
{
    while( count > 0 )
    {
        if( !setBit(map, addr + (--count)) )
        {
            return(false);
        }
    }

    return(true);
}
