// tree.h - c1's checked syntax tree, and the memory every part of the
// compiler allocates from.
// The grammar's actions build the tree through check.c, so every node here
// is already typed, with C's implicit conversions present as N_CONV nodes.
// Later passes read the tree as it stands.

#ifndef TREE_H
#define TREE_H

#include <stddef.h>
#include <stdio.h>

#include "diag.h"
#include "targetarith.h"
#include "types.h"

typedef struct Node Node;
typedef struct Symbol Symbol;

typedef enum NodeKind
{
    // expressions
    N_CONST,        // an integer constant, its value in bits.
                    // nameP "error" marks the stand-in for an expression
                    // that failed its checks.
    N_STRING,       // a string literal in strP, an array of char
    N_FIODEC,       // __fiodec("...") in strP, a word pointer to the text
    N_TYPE340,      // __type340("..."), strP its text as written.
                    // It is a const int array of its packed words.
                    // Once its value is taken it is a pointer to them, the
                    // block T3<k>.
    N_IDENT,        // symP
    N_NEG,
    N_COMPL,
    N_NOT,
    N_ADDR,
    N_DEREF,
    N_PREINC,
    N_PREDEC,
    N_POSTINC,
    N_POSTDEC,
    N_MUL,
    N_DIV,
    N_MOD,
    N_ADD,
    N_SUB,
    N_SHL,
    N_SHR,
    N_LT,
    N_GT,
    N_LE,
    N_GE,
    N_EQ,
    N_NE,
    N_BAND,
    N_BXOR,
    N_BOR,
    N_LAND,
    N_LOR,
    N_ASSIGN,
    N_OPASSIGN,     // op the binary node kind, aP the lvalue, bP the operand
    N_COND,
    N_COMMA,
    N_CALL,         // aP the function (a pointer to it), bP the argument list
    N_DPY,          // __dpy(x, y), aP x, bP y, op the intensity level 0-7
    N_DPYI,         // __dpyi(x, y), the same without the wait
    N_SBS,          // __sbs(k) or __sbs(k, n), op made by SBS_OP
    N_ROTL,         // a rotate left from <pdp1/rotate.h>, aP the value,
                    // bP the count, an int.
                    // typeP's width is 9, 18 or 36.
    N_ROTR,         // the same, right
    N_MEMBER,       // aP the struct or union, memberP
    N_COMPLIT,      // C99's ( type-name ) { ... }, typeP the unnamed
                    // object's type, aP its checked initializer.
                    // op is 1 for static storage at file scope, 0 for
                    // automatic.
    N_CAST,        // an explicit cast, op the conversion kind
    N_CONV,         // an implicit conversion, op the conversion kind
    // statements
    N_EXPRSTMT,
    N_COMPOUND,     // aP the list of items
    N_IF,
    N_WHILE,
    N_DO,
    N_FOR,          // aP init, bP condition, cP step, dP body, any NULL
    N_SWITCH,
    N_CASE,         // bits the value, aP the statement
    N_DEFAULT,
    N_LABEL,        // nameP, aP the statement
    N_GOTO,
    N_BREAK,
    N_CONTINUE,
    N_RETURN,
    N_NULLSTMT,
    N_ASM,          // __asm("..."), nameP the text with each %name a '\001'.
                    // aP holds the names' N_IDENT nodes, in order.
                    // strP is the text as written, bits the line count.
    // declarations
    N_DECL,         // symP, aP the checked initializer
    N_TAGDEF,       // tagP
    N_FUNCDEF,      // symP, aP the body
    // C99's designators, in an initializer list as parsed only.
    // The checked list holds its elements in member or index order without
    // them.
    N_DESIGINIT,    // a designated element, aP the designators in order,
                    // bP the initializer
    N_DESIGMEMBER,  // .name, in nameP
    N_DESIGINDEX,   // [constant], aP the index, unchecked
    N_INITLIST      // aP the list of elements, in member or index order.
                    // memberP is a union's initialized member.
                    // op INIT_GAP marks a subobject nothing initializes,
                    // which is zero.
} NodeKind;

// The op of an N_INITLIST standing in a checked list for a subobject that
// no initializer reaches, such as one a designator skipped.
// It keeps the list in member or index order.
// It adds nothing, and the subobject is zero.
#define INIT_GAP 1

// The op of an N_CONST folded from a ~.
// Its conversion to an unsigned type then takes its bits under
// #pragma complement(bits), or warns without the pragma.
// A constant folded from it again loses the mark.
#define CONST_COMPL 1

// The op of an N_CONST of an unsigned type converted from a negative one,
// as (unsigned)-1.
// It is meant by its value, so comparing a signed value with it draws no
// warning.
// A constant folded from it again loses the mark.
#define CONST_NEG 2

// Conversion kinds, for N_CONV and N_CAST.
typedef enum ConvKind
{
    CV_NONE,        // same representation, as a qualifier or a struct to itself
    CV_INT,         // integer to integer, __word included
    CV_PTR,         // pointer to pointer, same addressing
    CV_BYTE2WORD,   // byte address to word address
    CV_WORD2BYTE,   // word address to byte address
    CV_INT2PTR,
    CV_PTR2INT,
    CV_DECAY,       // array to a pointer to its first element
    CV_FUNC2PTR,    // function to a pointer to it
    CV_VOID,        // the value is discarded
    CV_I2F,         // integer to floating, exact to double, rounded to float
    CV_F2I,         // floating to integer, truncated toward zero
    CV_F2F          // floating to floating, rounded to float, else unchanged
} ConvKind;

// A string literal's characters, each up to 9 bits.
// len excludes the terminating zero C adds.
typedef struct StrLit
{
    unsigned short *charsP;
    int len;
} StrLit;

// The break system's instructions, __sbs's k.
#define SBS_ON 0
#define SBS_OFF 1
#define SBS_CLEAR 2
#define SBS_REQUEST 3
#define SBS_ENABLE 4
#define SBS_DISABLE 5
// The channels of the sixteen-channel break system.
#define SBS_CHANNELS 16
// SBS_OP makes an N_SBS node's op from the instruction k and its channel n,
// -1 for none given.
// SBS_KIND and SBS_CHANNEL take the two from an op.
#define SBS_OP(k, n) ((k) | (((n) + 1) << 3))
#define SBS_KIND(op) ((op) & 07)
#define SBS_CHANNEL(op) (((op) >> 3) - 1)

struct Node
{
    NodeKind kind;
    SrcLoc loc;
    Type *typeP;
    int op;
    Node *aP;
    Node *bP;
    Node *cP;
    Node *dP;
    Node *nextP;
    Symbol *symP;
    Member *memberP;
    Tag *tagP;
    TaBits bits;
    StrLit *strP;
    const char *nameP;
    int isLvalue;
};

// One line of an __asm text, split into the label it starts with, if any,
// and the code after it.
// The label is written "name,".
// The code has its "//" comment cut off and its blanks trimmed.
typedef struct AsmLine
{
    const char *labelP;
    size_t labelLen;            // 0 for no label
    const char *codeP;
    size_t codeLen;             // 0 for no code
} AsmLine;

void treeAsmLine(const char *lineP, size_t len, AsmLine *outP);
void *treeAlloc(size_t size);
char *treeStrdup(const char *sP);
Node *treeNew(NodeKind kind, SrcLoc loc);
Node *treeConst(SrcLoc loc, Type *typeP, TaBits bits);
Node *treeAppend(Node *listP, Node *itemP);
// The last list treeAppendTail appended to, and its last node.
typedef struct TreeTail
{
    Node *headP;
    Node *tailP;
} TreeTail;

Node *treeAppendTail(Node *listP, Node *itemP, TreeTail *kP);
void treeDumpUnit(FILE *outP, Node *unitP);
const char *treeNodeName(NodeKind kind);

#endif
