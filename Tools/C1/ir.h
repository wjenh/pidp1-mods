// ir.h - c1's intermediate form, each instruction gen.c writes, decoded.
// An instruction keeps its text, which the writer, the peephole pass and
// banks.c read.
// It also carries its opcode's row of the table, a record of what its
// operand is, and the tree node it computes.

#ifndef IR_H
#define IR_H

#include <stdio.h>

#include "tree.h"

struct Insn;

// The locations an opcode reads or writes.
enum
{
    LOC_AC = 01,
    LOC_IO = 02,
    LOC_OV = 04,                // the overflow flag
    LOC_MEM = 010,              // the word its operand names
    LOC_ALL = 020               // every location, as an IOT touches
};

// What an opcode's operand is to it.
typedef enum OpRole
{
    ROLE_NONE,                  // no operand
    ROLE_MEM,                   // a word it reads or writes, "i W" through W
    ROLE_IMM,                   // law's number, its complement, or address
    ROLE_SHIFT,                 // a shift count, "9s"
    ROLE_TARGET,                // a label, a function's entry, a routine,
                                // or with "i W" the word W holding the
                                // target
    ROLE_DATA,                  // a word of data after a call
    ROLE_FIELD,                 // dpy's intensity field, a break
                                // channel's field, or none
    ROLE_OVCALL                 // %%ovcall's "overlay, entry"
} OpRole;

// An opcode's properties.
enum
{
    OPF_SKIP = 01,              // it may skip the next instruction
    OPF_JUMP = 02,              // an unconditional transfer, ending a block
    OPF_CALL = 04,              // a call, returning past its data words
    OPF_IOT = 010,              // an in-out transfer, reading and writing all
    OPF_INDIRECT = 020          // the mnemonic is indirect ("jmp i", "jsp i")
};

// One row of the opcode table, for a mnemonic as gen.c writes it.
typedef struct OpInfo
{
    const char *nameP;          // "lac", "jmp i", "sza i", or "" for a
                                // data word
    int words;                  // the words it assembles to
    int time;                   // its microseconds, direct, or -1 when
                                // none is given
    int reads;                  // LOC_ bits
    int writes;                 // LOC_ bits
    int flags;                  // OPF_ bits
    OpRole role;
} OpInfo;

// What an operand is.
typedef enum OperandKind
{
    OPND_NONE,                  // the instruction has none
    OPND_FRAME,                 // a word of a function's frame
    OPND_STATIC,                // a word of a static object
    OPND_RUNTIME,               // a word of the run-time (__la, __args)
    OPND_ABS,                   // a word at a numeric address
    OPND_CONST,                 // a pool literal holding a number
    OPND_IMM,                   // an immediate number, law's or a data
                                // word's
    OPND_ADDR,                  // an address, as law sym, [sym] or a data
                                // word
    OPND_LABEL,                 // a label of the function
    OPND_ENTRY,                 // a C function's entry
    OPND_ROUTINE,               // a run-time routine (__ldb, __push)
    OPND_SHIFT,                 // a shift count
    OPND_COUNT,                 // a data word's count of words, "F3r-F3z"
    OPND_FIELD,                 // dpy's field
    OPND_OPAQUE                 // a text the recognizer does not know
} OperandKind;

// What the name an operand is built on names.
typedef enum NameClass
{
    NAME_NONE,                  // none, a number
    NAME_FRAME,                 // F<n>r, F<n>p<k>, F<n>a<k>, F<n>t<k>, ...
    NAME_STATIC,                // c_x, cs<f>_x, S<k>
    NAME_RUNTIME,               // __x
    NAME_LABEL,                 // F<n>L<k>
    NAME_ENTRY,                 // a function: c_f, Bc_f, F<n>i
    NAME_STRING,                // Str<k>
    NAME_FIODEC                 // Fio<k>, and __type340's T3<k>
} NameClass;

// An operand, interned once a function by its text and role.
typedef struct Operand
{
    const char *textP;          // as written
    OperandKind kind;
    OpRole role;
    int indirect;               // "i W", the word W holding the address
    NameClass nameClass;        // what baseP names
    const char *baseP;          // the name, NULL for a number
    int fn;                     // a frame word's function, F<fn>
    char part;                  // a frame word's part: r p a t z q b s
    int index;                  // and its number, p<index>
    long offset;                // words past baseP, or chars past its
                                // first for a byte address
    int byte;                   // set for a byte address, baseP*2 +
                                // offset
    unsigned long bits;         // a number's 18 bits, a shift's count
    Symbol *symP;               // the C object, when a helper recorded one
    int isVolatile;             // its type is volatile
    int addrTaken;              // its address is taken
    int shared;                 // a break handler writes it
    int recorded;               // a helper recorded it, not the recognizer
    struct Operand *nextP;      // the intern table's chain
} Operand;

// A block of a function's flow graph is a run of the list entered only at
// its first entry and left only after its last.
// A call's data words are the call's, so a block may end in them.
typedef struct Block
{
    int id;                     // its place in the function, from 0
    struct Insn *firstP;        // its first entry, a label or an instruction
    struct Insn *lastP;         // its last entry
    int isEntry;                // the function is entered here
    int isAsm;                  // an __asm statement's lines
    int toExit;                 // it may leave the function, by a return
                                // or a tail call
    int setjmpRet;              // it starts where a setjmp returns, which
                                // each longjmp to it returns to again
    int succCount;
    struct Block **succPP;      // by id
    int predCount;
    struct Block **predPP;      // by id
} Block;

// A function's flow graph, built after gen.c has written its code and
// before the peephole pass.
typedef struct Flow
{
    const char *nameP;          // the function's label
    int fn;                     // its number, its frame's F<fn>, or -1
                                // for none
    struct Insn *codeP;         // its list
    int count;
    Block **blocksPP;           // in the list's order
} Flow;

struct DfFunc;

// Control: the recognizer off, so only what the helpers recorded is known
// and the census must find opaque operands.
extern int gIrNoRecognize;
// Control: no edge from a call to a setjmp's return.
extern int gIrNoSetjmpEdges;
// While set, an __asm statement does only what its text says, as its rules
// for the programmer have it.
// It reads and writes the function's words it names and no other whose
// address is not taken, AC and IO hold nothing for it, and it skips the
// next word only where its last line may (irAsmSkips).
// loops.c sets it while it reads a loop that holds one.
// Every other pass takes an __asm statement to touch every word.
extern int gIrAsmByText;
// Control: an operand at a constant address written as it stands, whatever
// bank it is in.
extern int gIrAbsDirect;
// While set, during loops.c's region trials, the block holding each of
// these entries, or the first block after one that is in none, is an entry
// as the list's start is.
// Each is a way in from the code the list was cut from.
extern struct Insn *const *gIrEntriesPP;
extern int gIrEntries;
// -dump-ir: each function's code is kept for irDumpWrite.
extern int gIrDump;
// The tree node gen.c is generating, which every instruction carries.
extern Node *gIrNodeP;

// One function's operand records.
// They are kept on the function, so its passes, run after later functions
// are generated, decode with its records.
typedef struct IrTables IrTables;

const OpInfo *irOpInfo(const char *opP);
void irBeginFunction(void);
IrTables *irTables(void);
void irUseTables(IrTables *tP);
void irNoteWord(const char *textP, Symbol *symP);
void irNoteConst(const char *textP, unsigned long bits);
int irLoadForm(unsigned long bits, const char **opPP, char *argP, size_t size);
void irNoteOffset(const char *textP, const char *baseP, int words);
void irNoteIndirect(const char *textP, const char *wordP);
void irDecode(struct Insn *iP);
const char *irConstOperand(const char *opP, const char *argP, int bank);
const Operand *irRenamed(const Operand *oP, const char *textP, const char *baseP);
int irAsmSkips(const struct Insn *firstP, const struct Insn *lastP);
int irAsmOperand(const char *textP, const char *labelP);
const char *irKindName(OperandKind kind);
Flow *irBuildFlow(const char *nameP, int fn, struct Insn *firstP);
void irDumpFunction(const Flow *flowP, const struct DfFunc *dfP);
void irDumpWrite(FILE *outP);

#endif
