// tree.h - a program as trees, and the things its names stand for.

#ifndef _TREE_H
#define _TREE_H

#include <stdbool.h>
#include <stdio.h>

#include "diag.h"

struct Compiler;
struct Node;
struct Scope;
struct Stmt;
struct Routine;
struct Module;
struct Token;

typedef enum Operator
{
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_SHIFT,
    OP_EQL, OP_NEQ,                 // all forms, which compare the 18 bits
    OP_LSS, OP_LEQ, OP_GTR, OP_GEQ, // the signed and the address forms
    OP_LSSU, OP_LEQU, OP_GTRU, OP_GEQU,
    OP_AND, OP_OR, OP_XOR, OP_EQV,
    OP_ADDU, OP_SUBU                // made by lower.c, in unsigned arithmetic
} Operator;

typedef enum NodeKind
{
    NODE_CONSTANT,
    NODE_NAME,                      // an address, an object and an offset in words
    NODE_LINKED,                    // the value of an EXTERNAL LITERAL
    NODE_FETCH,                     // the word at the address leftP, or a field of it
    NODE_ASSIGN,                    // rightP stored at the address leftP, or in a field there
    NODE_FIELD,                     // an address with a field, until the node that uses the address takes the field
    NODE_NEGATE,
    NODE_NOT,
    NODE_BINARY,
    NODE_ABS,
    NODE_SIGN,
    NODE_EXTREME,                   // the operand for which op holds, MAX and MIN
    NODE_REF,                       // the address of a new word that holds the value
    NODE_CALL,                      // of the address leftP, with the actuals in listP
    NODE_BLOCK,                     // the actions in listP
    NODE_IF,                        // testP, leftP, and rightP or NULL
    NODE_CASE,
    NODE_SELECT,
    NODE_LOOP,
    NODE_LEAVE,                     // labelP, with leftP or NULL
    NODE_EXITLOOP,                  // loopP, with leftP or NULL
    NODE_RETURN,                    // leftP or NULL
    NODE_COMMENT,                   // a CODECOMMENT's text
    NODE_INITIALIZE,                // objectP is given its initial values
    NODE_POINTER,                   // the character pointer offset characters past the word at the address leftP
    NODE_SIGNAL,                    // a call of the library's objectP, with the actuals in listP
    NODE_ENABLE,                    // the handler leftP, with the names of data in listP
    NODE_INSTRUCTIONS,              // the instructions of machineP in place, with the operands in listP
    NODE_CONDITION                  // made by lower.c, an IF that is an operand
} NodeKind;

// One initial value of a data segment as it is written, or a group of them.
typedef struct InitItem
{
    struct Node *valueP;            // of one word, or NULL for a group
    struct InitItem *groupP;
    int count;                      // how often the item is repeated
    struct InitItem *nextP;
} InitItem;

typedef enum Storage
{
    STORE_OWN,
    STORE_GLOBAL,
    STORE_EXTERNAL,
    STORE_PLIT,
    STORE_LOCAL,
    STORE_REGISTER,
    STORE_FORMAL,
    STORE_TEMPORARY
} Storage;

// What a data segment with initial values must be in C.
typedef enum TableKind
{
    TABLE_WORDS,                    // numbers only
    TABLE_ADDRESSES,                // with addresses of data
    TABLE_ROUTINES,                 // with addresses of routines
    TABLE_POINTERS,                 // with character pointers
    TABLE_MIXED                     // with more than one of these
} TableKind;

// How a routine is called.
typedef enum LinkageType
{
    LINKAGE_PLAIN,                  // as c1 calls a function
    LINKAGE_BLOCK,                  // F10, with the address of a block that has the actuals
    LINKAGE_JSP,
    LINKAGE_JDA,
    LINKAGE_INTERRUPT               // only a break calls it
} LinkageType;

#define REGISTER_AC 0
#define REGISTER_IO 1
#define REGISTER_COUNT 2

typedef struct Linkage
{
    const char *nameP;
    LinkageType type;
    int inputs[REGISTER_COUNT];     // the register of each actual
    int inputCount;
    int outputs[REGISTER_COUNT];
    int outputCount;
    int channel;                    // of LINKAGE_INTERRUPT, or -1
} Linkage;

// What a program section can be for.
typedef enum StorageClass
{
    CLASS_OWN,
    CLASS_GLOBAL,
    CLASS_PLIT,
    CLASS_CODE,
    CLASS_COUNT
} StorageClass;

#define ANY_BANK (-1)

// A program section.
typedef struct Psect
{
    const char *nameP;
    SourcePos pos;
    int bank;                       // or ANY_BANK to let c1 choose
    const struct Psect *nextP;
} Psect;

// A data segment or a routine.
// Several names can stand for one.
typedef struct Object
{
    const char *nameP;
    const char *cNameP;
    SourcePos pos;
    Storage storage;
    bool isRoutine;
    bool isNoValue;
    bool isVolatile;
    bool isDefined;                 // its module has the declaration that allocates it
    bool isUsed;                    // the C file uses the name
    bool isWritten;                 // the C file has the definition
    bool isExposed;                 // an OWN that a GLOBAL BIND lets other modules use
    int words;                      // 0 if not known
    int formals;                    // of a routine, or -1 if not known
    const Linkage *linkageP;        // of a routine, or NULL for the usual one
    const Psect *psectP;            // where it is, or NULL if that is not known
    InitItem *initP;
    TableKind tableKind;
    struct Routine *routineP;       // the routine that has this local, or NULL
    struct Module *moduleP;
    struct Object *definedP;        // of an external object, the other module's object, or NULL
    struct Node *aliasP;            // of an external object, what the other module's GLOBAL BIND gives
    bool isResolving;               // the value of aliasP is being looked for
    bool isResolved;
    struct Object *nextP;           // in the module's data or the routine's locals
    struct Object *nextExternalP;
} Object;

// A piece of some am1 text, and the name of a segment after it or NULL.
typedef struct Am1Part
{
    const char *textP;
    struct Node *nameP;
    struct Am1Part *nextP;
} Am1Part;

// What a C function that stands for machine instructions does.
typedef enum MachineCode
{
    MACHINE_JSP,                    // calls a routine in an am1 file
    MACHINE_JDA,
    MACHINE_IOT,
    MACHINE_IOTSKIP,
    MACHINE_ROTATE,
    MACHINE_TEST_WORD,
    MACHINE_SENSE,
    MACHINE_FLAG,
    MACHINE_SET_FLAG,
    MACHINE_CLEAR_FLAG,
    MACHINE_SBS_ON,
    MACHINE_SBS_OFF,
    MACHINE_SBS_CLEAR,
    MACHINE_SBS_REQUEST,
    MACHINE_SBS_ENABLE,
    MACHINE_SBS_DISABLE,
    MACHINE_DPY,
    MACHINE_DPYI,
    MACHINE_SHIFT,                  // this code and those after it need no C function
    MACHINE_ACTUAL_COUNT,
    MACHINE_ACTUAL,
    MACHINE_BLOCK,
    MACHINE_MACHOP,                 // am1 text from the program
    MACHINE_MACHSKIP
} MachineCode;

// A C function for the calls that differ only in their operands, or the same instructions in place.
// inputs and outputs have one bit for each register.
typedef struct Machine
{
    MachineCode code;
    const Object *routineP;         // the routine to call, or NULL if its address is the first operand
    int number;                     // an IOT's code, a rotation, a channel, a level or a flag, or -1
    unsigned inputs;
    unsigned outputs;               // the registers that the function stores at addresses passed to it
    Object *objectP;                // the function, made at the first place that needs it
    struct Machine *nextP;
} Machine;

// The label of a block.
typedef struct Label
{
    const char *nameP;
    SourcePos pos;
    struct Routine *routineP;       // where it is declared
    bool isUsed;                    // the label is on a block
    bool isOpen;                    // the label's block is being parsed
    struct Target *targetP;         // while lower.c is in the block
} Label;

// The labels lowP TO highP of an arm.
// highP is NULL if it is a single value.
typedef struct Range
{
    struct Node *lowP;
    struct Node *highP;
    struct Range *nextP;
} Range;

// One action of a CASE or a SELECT, with its labels.
typedef struct Arm
{
    SourcePos pos;
    Range *rangesP;
    bool isInrange;
    bool isOutrange;
    bool isOtherwise;
    bool isAlways;
    struct Node *actionP;
    struct Arm *nextP;
} Arm;

typedef struct Loop
{
    struct Loop *outerP;
    Object *indexP;                 // or NULL if the loop has a test
    bool isUnsigned;
    bool isDown;
    struct Node *fromP;
    struct Node *toP;               // or NULL for no end test
    struct Node *byP;
    struct Node *testP;
    bool isUntil;
    bool testsLast;
    struct Node *bodyP;
    struct Target *targetP;         // while lower.c is in the loop
} Loop;

typedef struct Node
{
    NodeKind kind;
    SourcePos pos;
    struct Node *nextP;             // in a list
    Operator op;
    int value;                      // of a constant, its 18 bits
    bool isNegative;                // the constant was made as a negative number, not as bits
    bool isOrdered;                 // its place among operands with effects matters
    bool hasEffects;                // evaluating it can change something
    bool isSigned;                  // the field's top bit is its sign
    bool isNoValue;                 // the call or the assignment gives no value
    bool isChar;                    // a fetch or an assignment of a character, and leftP is its pointer
    bool hasValue;                  // the block's last action is its value
    bool isOne;                     // SELECTONE
    bool isUnsigned;                // SELECTU
    Object *objectP;
    int offset;
    const char *textP;              // a CODECOMMENT's, or a linked literal's name or a signal function's
    struct Node *leftP;
    struct Node *rightP;
    struct Node *testP;
    struct Node *positionP;         // of a field, or NULL for the entire word
    struct Node *sizeP;
    struct Node *listP;
    Arm *armsP;
    int low;                        // CASE's range, as signed numbers
    int high;
    Loop *loopP;
    Label *labelP;
    const Machine *machineP;
    Am1Part *partsP;                // of a MACHOP, the program's text
} Node;

typedef struct NodeList
{
    Node *firstP;
    Node **lastPP;
} NodeList;

typedef enum SymbolKind
{
    SYM_ERROR,                      // a name whose declaration was wrong or missing
    SYM_DATA,
    SYM_ROUTINE,
    SYM_LITERAL,
    SYM_BIND,                       // valueP is what it stands for
    SYM_LABEL,
    SYM_STRUCTURE,
    SYM_FIELD,                      // valueP is the list of its components
    SYM_FIELD_SET,
    SYM_ACTUAL,                     // a structure's formal in a reference, and valueP is its actual
    SYM_FUNCTION,
    SYM_LINKAGE,
    SYM_MACRO,
    SYM_UNDECLARED                  // hidden by UNDECLARE
} SymbolKind;

typedef enum Function
{
    FUNCTION_ABS,
    FUNCTION_SIGN,
    FUNCTION_EXTREME,
    FUNCTION_SIGNAL,
    FUNCTION_SIGNAL_STOP,
    FUNCTION_SETUNWIND,
    FUNCTION_CHARS,                 // one of those in chars.c
    FUNCTION_MACHINE                // one that BUILTIN declares
} Function;

// A formal of a structure.
typedef struct StructureFormal
{
    const char *nameP;
    SourcePos pos;
    int bodyUses;                   // how often the body uses the formal
    int sizeUses;
    struct Node *defaultP;          // of an allocation formal, or NULL
} StructureFormal;

typedef struct Structure
{
    const char *nameP;
    SourcePos pos;
    bool isPredeclared;
    StructureFormal *formalsP;      // the access formals, then the allocation formals
    int accessCount;
    int formalCount;                // of both kinds
    int baseUses;                   // how often the body uses the structure's name
    const struct Token *sizeP;      // or NULL if the structure has none
    const struct Token *bodyP;
    struct Scope *scopeP;           // the scope of the declaration, as it was then
    bool isPlain;                   // all of the body is always evaluated once
    bool isQuiet;                   // the body has no assignment and no call
} Structure;

// One of the fields that a field attribute or a set has.
typedef struct FieldUse
{
    const struct Symbol *symbolP;
    struct FieldUse *nextP;
} FieldUse;

// What a structure attribute and a field attribute say about a segment.
typedef struct Shape
{
    const Structure *structureP;
    bool isRef;                     // the segment holds the address of the structure
    Node **valuesPP;                // for each formal, the allocation values or NULL
    int words;                      // 0 if not known
    FieldUse *fieldsP;
} Shape;

typedef struct Symbol
{
    const char *nameP;
    SymbolKind kind;
    SourcePos pos;
    struct Symbol *nextP;           // the next in the same scope
    Object *objectP;
    Node *valueP;
    Label *labelP;
    bool isRoutine;                 // of a bind
    bool isNoValue;                 // of a routine or a bind to one
    const Shape *shapeP;            // or NULL if it has no structure
    const Structure *structureP;    // of SYM_STRUCTURE
    FieldUse *fieldsP;              // of SYM_FIELD_SET
    Function function;
    Operator op;                    // of FUNCTION_EXTREME
    const struct CharFunction *charFunctionP;
    const struct Builtin *builtinP; // of FUNCTION_MACHINE
    const Linkage *linkageP;        // of SYM_LINKAGE or a bind to a routine
    const struct Macro *macroP;     // of SYM_MACRO
    bool isCompileTime;             // a literal that %ASSIGN can change
    bool isHidden;                  // UNDECLARE hides the name in the scope that declares it
} Symbol;

typedef struct Scope
{
    Symbol *symbolsP;
    struct Scope *outerP;
    bool setsDefault;               // the scope has a STRUCTURE switch
    const Shape *defaultP;          // the structure of that switch, or NULL for no default structure
    const Linkage *linkageP;        // the linkage of a routine that names none
    const Psect *psectsPP[CLASS_COUNT]; // the program section of a declaration that names none
    unsigned switches;              // the plain switches that are on, one bit for each
    bool isCommon;                  // the LANGUAGE switch has COMMON
} Scope;

typedef struct Routine
{
    Object *objectP;
    struct Routine *outerP;
    Object **formalsPP;
    int formalCount;
    Object *localsP;                // formals are not among them
    Object **lastLocalPP;
    Node *bodyP;
    Node *enableP;                  // its ENABLE, or NULL
    Object *signalP;                // the vector for its signals, made by lower.c, or NULL
    struct Stmt *stmtsP;            // made by lower.c
    int temporaries;
    int targets;
    struct Routine *nextP;
} Routine;

// A line that a C1 switch gives.
typedef struct Pragma
{
    const char *textP;
    struct Pragma *nextP;
} Pragma;

// A name that other modules can use.
typedef struct GlobalName
{
    const char *nameP;
    SourcePos pos;
    Object *objectP;                // or NULL
    Node *valueP;                   // of a literal or a bind
    bool isLiteral;
    struct Module *moduleP;
    struct GlobalName *nextP;
} GlobalName;

typedef struct Module
{
    const char *nameP;
    SourcePos pos;
    const char *mainNameP;
    SourcePos mainPos;
    Object *mainP;
    Object *dataP;                  // OWN, GLOBAL and PLIT, in order
    Object **lastDataPP;
    Object *externalsP;             // one for each EXTERNAL name, and each GLOBAL object that was EXTERNAL first
    Object **lastExternalPP;
    Routine *routinesP;             // in the order their definitions end
    Routine **lastRoutinePP;
    Machine *machinesP;
    const Psect *psectsP;
    Pragma *pragmasP;
    GlobalName *globalsP;
    GlobalName **lastGlobalPP;
    int names;                      // numbers given to C names so far
    const char *cFileNameP;
    struct Module *nextP;
} Module;

Node *newNode(struct Compiler *compP, NodeKind kind, SourcePos pos);
void startList(NodeList *listP);
void appendNode(NodeList *listP, Node *nodeP);
bool isConstant(const Node *nodeP);
bool isLinkTime(const Node *nodeP);
bool isLocalStorage(const Object *objectP);
bool isSameTree(const Node *leftP, const Node *rightP);
bool isIncrement(const Node *nodeP);
Node *nameInValue(Node *nodeP);
TableKind wordKind(const Node *nodeP);

Node *makeConstant(struct Compiler *compP, SourcePos pos, int value);
Node *makeNumber(struct Compiler *compP, SourcePos pos, int number);
Node *makeName(struct Compiler *compP, SourcePos pos, Object *objectP);
Node *makeUnary(struct Compiler *compP, SourcePos pos, NodeKind kind, Node *operandP);
Node *makeBinary(struct Compiler *compP, SourcePos pos, Operator op, Node *leftP, Node *rightP);
Node *makeExtreme(struct Compiler *compP, SourcePos pos, Operator op, Node *leftP, Node *rightP);
Node *makeIndex(struct Compiler *compP, SourcePos pos, Node *addressP, Node *indexP);
Node *makeField(struct Compiler *compP, SourcePos pos, Node *addressP, Node *positionP, Node *sizeP, bool isSigned);
Node *makeFetch(struct Compiler *compP, SourcePos pos, Node *addressP);
Node *makeAssign(struct Compiler *compP, SourcePos pos, Node *addressP, Node *valueP);
Node *makePointer(struct Compiler *compP, SourcePos pos, Node *addressP);
Node *makeCharFetch(struct Compiler *compP, SourcePos pos, Node *pointerP);
Node *makeCharAssign(struct Compiler *compP, SourcePos pos, Node *pointerP, Node *valueP);
Node *copyNode(struct Compiler *compP, SourcePos pos, const Node *nodeP);
void markNode(Node *nodeP);
void dumpTree(FILE *outP, const Node *nodeP, int depth);

#endif
