// check.h - c1's semantic checks.
// The grammar's actions call these to build the checked tree.
// Declarations are entered into the scopes as they are read, since the lexer
// needs typedef names immediately.
// Every expression comes back typed, with C's implicit conversions made
// explicit as N_CONV nodes and its constant parts folded in the target's
// arithmetic.

#ifndef CHECK_H
#define CHECK_H

#include "diag.h"
#include "symbols.h"
#include "tree.h"
#include "types.h"

// Type-specifier keywords, as bits of DeclSpec.words.
#define TW_VOID 0x001
#define TW_CHAR 0x002
#define TW_SHORT 0x004
#define TW_INT 0x008
#define TW_LONG 0x010
#define TW_SIGNED 0x020
#define TW_UNSIGNED 0x040
#define TW_WORD 0x080
#define TW_FLOAT 0x100
#define TW_DOUBLE 0x200
#define TW_BOOL 0x400

// Declaration specifiers, gathered as the grammar reads them.
typedef struct DeclSpec
{
    SrcLoc loc;
    int storage;
    int quals;
    int words;
    int longCount;
    Type *namedP;           // a struct, union, enum or typedef name
    Tag *tagRefP;           // "struct S" named without a body
    int tagRefOuter;        // ... and found in an enclosing scope
    int tagDefined;         // a tag body was read
    Type *typeP;            // the resolved type, once pushed
    SrcLoc storageLoc;
    int isInline;           // the function specifier inline (C99 6.7.4)
    SrcLoc inlineLoc;
} DeclSpec;

// One step of a declarator, from the name outward.
typedef enum DeriveKind
{
    D_POINTER,
    D_ARRAY,
    D_FUNCTION
} DeriveKind;

typedef struct ParamList
{
    Param *firstP;
    int isVariadic;
    int isPrototype;        // 0 for an old-style identifier list or ()
} ParamList;

typedef struct Derive
{
    DeriveKind kind;
    int quals;              // the pointer's qualifiers, not its target's
    long arrayLen;          // -1 when not given
    ParamList *paramsP;
    SrcLoc loc;
    struct Derive *nextP;
} Derive;

typedef struct Declarator
{
    const char *nameP;      // NULL for an abstract declarator
    SrcLoc loc;
    Derive *firstP;
} Declarator;

// A deliberate fault, set by -fcontrol-no-implicit-warnings, that proves a
// test of these warnings can fail.
// It drops the "defaults to 'int'" and "control reaches end" warnings.
extern int gCheckNoImplicitWarnings;

// A deliberate fault, set by -fcontrol-no-local-warnings, that proves a test
// of these warnings can fail.
// It drops the "function returns address of local variable" and "may be
// used uninitialized" warnings.
extern int gCheckNoLocalWarnings;

// A deliberate fault, set by -fcontrol-rotate-reversed, that proves a test of
// the rotates can fail.
// Each rotate recognized becomes the other way's.
extern int gCheckRotateReversed;

// -fno-rotate-idiom clears it.
// Then (x << n) | (x >> (W - n)) on an unsigned, a __word or an unsigned
// long stays two shifts, not the rotate it equals.
extern int gCheckRotateIdiom;

// The number of parameters of the program's main as defined, 0 or 2, or
// -1 until a definition is checked.
// A main with two gets its command line.
// Any other list is refused at the definition.
extern int gCheckMainParams;

void checkReset(void);
void checkProgramFile(int programFile);
void checkComplementScan(const char *textP, size_t len);
int checkComplementPragma(SrcLoc loc, const char *textP);
void checkDrumTextUnit(Node *unitP);
int checkDrumText(void);
Node *checkUnitEnd(Node *itemsP);
Node *checkTakePending(Node *itemsP);

// declaration specifiers
DeclSpec *specStorage(int storage, SrcLoc loc);
DeclSpec *specQual(int qual, SrcLoc loc);
DeclSpec *specInline(SrcLoc loc);
DeclSpec *specWord(int word, SrcLoc loc);
DeclSpec *specNamed(Type *typeP, SrcLoc loc);
DeclSpec *specTypedefName(const char *nameP, SrcLoc loc);
DeclSpec *specMerge(DeclSpec *aP, DeclSpec *bP);
DeclSpec *specPush(DeclSpec *specP);
DeclSpec *specTop(void);
void specPop(void);
void specClear(void);

// declarators
Declarator *declNamed(const char *nameP, SrcLoc loc);
Declarator *declAbstract(SrcLoc loc);
Declarator *declAddArray(Declarator *dP, Node *sizeP, SrcLoc loc);
Declarator *declAddFunction(Declarator *dP, ParamList *paramsP, SrcLoc loc);
Declarator *declAddPointers(Declarator *dP, Derive *pointersP);
Derive *derivePointer(int quals, Derive *innerP, SrcLoc loc);
ParamList *paramsNew(Param *firstP, int isVariadic, int isPrototype);
Param *paramDeclare(DeclSpec *specP, Declarator *dP, SrcLoc loc);
Param *paramIdentifier(const char *nameP, SrcLoc loc);
Param *paramAppend(Param *listP, Param *pP);
Type *typeFromName(DeclSpec *specP, Declarator *dP);

// declarations
Symbol *declareSymbol(DeclSpec *specP, Declarator *dP, int hasInit);
Node *forDeclaration(DeclSpec *specP, Node *itemsP);
Node *declInit(Symbol *symP, Node *initP, SrcLoc loc);
Node *declEmpty(DeclSpec *specP, SrcLoc loc);
Tag *tagBegin(TypeKind kind, const char *nameP, SrcLoc loc);
DeclSpec *tagEnd(Tag *tagP, SrcLoc loc);
DeclSpec *tagReference(TypeKind kind, const char *nameP, SrcLoc loc);
void memberDeclare(DeclSpec *specP, Declarator *dP, Node *widthP, SrcLoc loc);
void enumConstant(const char *nameP, Node *valueP, SrcLoc loc);
Node *initList(Node *elementsP, SrcLoc loc);
Node *desigMember(const char *nameP, SrcLoc loc);
Node *desigIndex(Node *indexP, SrcLoc loc);
Node *desigRange(Node *lowP, Node *highP, SrcLoc loc);
Node *initDesignated(Node *designatorsP, Node *initP, SrcLoc loc);
Node *exprCompoundLiteral(Type *typeP, Node *listP, SrcLoc loc);

// functions
Symbol *functionBegin(DeclSpec *specP, Declarator *dP, SrcLoc loc);
void functionParamsDone(void);
Node *functionEnd(Symbol *symP, Node *bodyP);

// statements
void blockBegin(void);
void blockEnd(void);
void checkBraceClose(SrcLoc loc);
Node *stmtCompound(Node *itemsP, SrcLoc loc);
Node *stmtExpr(Node *exprP, SrcLoc loc);
Node *stmtNull(SrcLoc loc);
Node *stmtAsm(StrLit *strP, SrcLoc loc);
Node *asmAtFileScope(StrLit *strP, SrcLoc loc);
Node *stmtIf(Node *condP, Node *thenP, Node *elseP, SrcLoc loc);
void loopBegin(void);
Node *stmtWhile(Node *condP, Node *bodyP, SrcLoc loc);
Node *stmtDo(Node *bodyP, Node *condP, SrcLoc loc);
Node *stmtFor(Node *initP, Node *condP, Node *stepP, Node *bodyP, SrcLoc loc);
Node *stmtForDecl(Node *declsP, Node *condP, Node *stepP, Node *bodyP, SrcLoc loc);
Node *switchBegin(Node *exprP, SrcLoc loc);
Node *stmtSwitch(Node *switchP, Node *bodyP);
Node *stmtCase(Node *valueP, Node *stmtP, SrcLoc loc);
Node *stmtDefault(Node *stmtP, SrcLoc loc);
Node *stmtLabel(const char *nameP, Node *stmtP, SrcLoc loc);
Node *stmtGoto(const char *nameP, SrcLoc loc);
Node *stmtBreak(SrcLoc loc);
Node *stmtContinue(SrcLoc loc);
Node *stmtReturn(Node *exprP, SrcLoc loc);

// expressions
Node *exprIdent(const char *nameP, SrcLoc loc);
Node *exprString(StrLit *strP, SrcLoc loc);
Node *exprFiodec(StrLit *strP, SrcLoc loc);
Node *exprType340(Node *argP, SrcLoc loc);
Node *exprFloat(const char *textP, SrcLoc loc);
Node *exprIndex(Node *arrayP, Node *indexP, SrcLoc loc);
Node *exprCall(Node *fnP, Node *argsP, SrcLoc loc);
Node *exprDpy(Node *argsP, int wait, SrcLoc loc);
Node *exprSbs(Node *argsP, SrcLoc loc);
Node *exprRotate(Node *argsP, NodeKind kind, SrcLoc loc);
Node *exprRotateName(NodeKind kind, SrcLoc loc);
Node *exprMember(Node *objP, const char *nameP, int arrow, SrcLoc loc);
Node *exprIncDec(NodeKind kind, Node *opP, SrcLoc loc);
Node *exprUnary(NodeKind kind, Node *opP, SrcLoc loc);
Node *exprUnaryPlus(Node *opP, SrcLoc loc);
Node *exprSizeofExpr(Node *opP, SrcLoc loc);
Node *exprSizeofType(Type *typeP, SrcLoc loc);
Node *exprCast(Type *typeP, Node *opP, SrcLoc loc);
Node *exprBinary(NodeKind kind, Node *aP, Node *bP, SrcLoc loc);
Node *exprCond(Node *condP, Node *aP, Node *bP, SrcLoc loc);
Node *exprAssign(Node *lhsP, Node *rhsP, SrcLoc loc);
Node *exprOpAssign(NodeKind kind, Node *lhsP, Node *rhsP, SrcLoc loc);
Node *exprComma(Node *aP, Node *bP, SrcLoc loc);
int exprIntConstant(Node *exprP, long long *valueP);

// Nonzero when control can leave the statement at its end.
// noReturnCallP says which expression statements are calls that never
// return.
int checkStmtCompletes(Node *nP, int (*noReturnCallP)(Node *eP));

#endif
