// tree.h - the program as a tree, and the names declared in it.

#ifndef _TREE_H
#define _TREE_H

#include "lex.h"

typedef enum Type
{
    TYPE_NONE,                      // a procedure that gives no value
    TYPE_ERROR,                     // unknown because of an error already reported
    TYPE_INTEGER,
    TYPE_REAL,
    TYPE_LONG,                      // a real of more words
    TYPE_BOOLEAN,
    TYPE_LABEL,                     // a designational expression
    TYPE_STRING,
    TYPE_FILE,
    TYPE_FORMAT,
    TYPE_LIST
} Type;

typedef enum SymbolKind
{
    SYM_ERROR,                      // a name whose declaration was wrong or missing
    SYM_VARIABLE,
    SYM_ARRAY,
    SYM_SWITCH,
    SYM_PROCEDURE,
    SYM_LABEL,
    SYM_STRING,
    SYM_FILE,
    SYM_FORMAT,
    SYM_LIST,                       // analyze.c makes it a procedure
    SYM_DEFINE,                     // replaced as it is read, so none is in the tree
    SYM_UNSPECIFIED                 // a formal parameter with no specification yet
} SymbolKind;

struct Node;
struct Scope;
struct Symbol;
struct Unit;
struct NameClass;

// A declared file.
typedef struct FileFacts
{
    const char *nameP;              // c1's name of the device or file, or NULL
    const char *optionsP;           // c1's options with a comma before each, or NULL
    bool canRead;
    bool canWrite;
    long record;                    // the words of a record, 0 for a text file
} FileFacts;

// One word of a format's table, as it is written in C.
typedef struct FormatWord
{
    const char *textP;
    struct FormatWord *nextP;
} FormatWord;

// A declared format, as the table the library reads.
typedef struct Format
{
    FormatWord *wordsP;
    FormatWord **lastWordPP;
    int count;
    bool hasReals;                  // it has a phrase for real values
    bool takesValues;               // it has an asterisk, for which an expression can be given
} Format;

// The text of a definition.
typedef struct Define
{
    Token *tokensP;
    size_t count;
    int parameters;
} Define;

// The bounds of an array, shared by every array of one segment.
typedef struct ArrayShape
{
    int dimensions;
    long *lowersP;
    long *uppersP;
    long *stridesP;                 // the elements from one value of each subscript to the next
    long elements;
    long origin;                    // the index of the element with all subscripts 0, negated
    bool fromLower;                 // each lower bound is subtracted, since the origin is too far away
} ArrayShape;

// How an array is kept.
typedef enum ArrayPlace
{
    ARRAY_STATIC,                   // a C array
    ARRAY_POINTER,                  // on the stack, with its origin in one word
    ARRAY_DESCRIBED                 // on the stack, with a descriptor
} ArrayPlace;

typedef struct Symbol
{
    const char *nameP;
    SymbolKind kind;
    Type type;                      // of the variable, the elements or the value
    SourcePos pos;
    struct Scope *scopeP;           // where it is declared
    struct Symbol *nextP;           // the next in the same scope
    bool isOwn;

    // A formal parameter.
    bool isFormal;
    bool byValue;
    bool isAssigned;                // by name, and the body can assign to it
    bool byAddress;                 // of an external, C is given the variable's address
    bool needsOwn;                  // of an external, the actual must be an own array

    // An array, 0 if a formal's use has not shown it yet.
    int dimensions;
    bool isMisused;                 // a wrong number of subscripts was reported

    // A procedure.
    // A formal one has no scope and no body.
    // Its count comes from the first call of it, and is -1 until then.
    int parameterCount;
    struct Scope *formalsP;
    bool isStandard;
    bool isTransfer;                // "read" or "write", which are statements
    bool isExtreme;                 // "max" or "min", which check.c makes an operator
    bool givesValue;                // the body assigns to the procedure's name
    const char *cNameP;             // of an external, what C calls it, otherwise NULL
    const char *headerP;            // of an external, the C header that declares it, or NULL
    bool isInterrupt;               // a break calls it, and nothing else can
    int channel;                    // of an interrupt procedure, or -1
    struct Symbol *nextListedP;     // the next external or interrupt procedure
    SourcePos firstCallPos;
    struct Node *firstCallP;

    struct Node *nodeP;             // the declaration, or the labeled statement

    FileFacts *fileP;               // of a declared file
    Format *formatP;                // of a declared format
    Define *defineP;                // of a definition
    bool isList;                    // a procedure that was declared as a list
    bool isRead;                    // a list that a READ can use
    bool mustRead;                  // one that a READ uses, so it can hold only variables

    // What analyze.c decides.
    bool isShared;                  // used outside its C function
    bool isVolatile;                // a break can use it
    bool escapes;                   // a label or switch that is reached by longjmp
    bool isPassed;                  // an array that is an actual parameter
    bool controlsList;              // the variable of a for statement with several elements
    bool needsFunction;             // a switch that is a C function, not a C switch in place
    int number;                     // a label's number, as such a function returns it, or 0
    int mark;                       // the last search that reached it
    ArrayShape *shapeP;             // NULL if the bounds are not constant
    ArrayPlace arrayPlace;
    struct NameClass *classP;       // of a formal by name, those it is passed on to and from
    struct Unit *unitP;             // of a procedure or switch, its C function
} Symbol;

typedef enum ScopeKind
{
    SCOPE_ENVIRONMENT,
    SCOPE_PROGRAM,
    SCOPE_BLOCK,
    SCOPE_FORMALS,
    SCOPE_BODY,
    SCOPE_FOR
} ScopeKind;

typedef struct Scope
{
    ScopeKind kind;
    int number;                     // for telling apart equal names
    struct Scope *outerP;
    struct Scope *innerP;           // the first scope within this one
    struct Scope *nextP;            // the next within the same outer one
    Symbol *symbolsP;
    Symbol **lastSymbolPP;
    Symbol *procedureP;             // of SCOPE_FORMALS, the procedure
    bool takesStack;                // of a block, it has arrays on the stack
    Symbol *firstFileP;             // of a block, the files it declares
    Symbol *lastFileP;
} Scope;

typedef enum NodeKind
{
    // Expressions.
    NODE_ERROR,
    NODE_INTEGER,
    NODE_REAL,
    NODE_BOOLEAN,
    NODE_STRING,
    NODE_NAME,
    NODE_SUBSCRIPT,                 // a name, then the subscripts
    NODE_CALL,                      // a function or a procedure statement, then the actuals
    NODE_UNARY,
    NODE_BINARY,
    NODE_ROW,                       // an array's row, "a[i, *]", then the subscripts before the last
    NODE_FREE,                      // the "/" of free field
    NODE_WORDS,                     // the "*" of unedited words
    NODE_SPACING,                   // "no", "dbl" or "page"
    NODE_SLICE,                     // the word, whose bits from "first" down it is
    NODE_SETTING,                   // an assignment in an expression, one variable and the expression
    NODE_CONDITIONAL,               // the condition and two expressions

    // Statements.
    NODE_BLOCK,                     // the declarations, then the statements
    NODE_COMPOUND,
    NODE_DUMMY,
    NODE_ASSIGN,                    // the destinations, then the expression
    NODE_GOTO,
    NODE_IF,                        // the condition and one or two statements
    NODE_FOR,                       // the variable, the elements, then the statement
    NODE_FORVALUE,
    NODE_FORSTEP,                   // first, step and limit
    NODE_FORWHILE,                  // the value and the condition
    NODE_WHILE,                     // the condition, then the statement
    NODE_UNTIL,                     // the statement, then the condition
    NODE_CASE,                      // the expression, then the statements it chooses from
    NODE_FILL,                      // the array's row, then the constants
    NODE_ASM,                       // the text, then each variable in it, in order
    NODE_LABELED,                   // the statement
    // A READ or WRITE.
    // The parser gives it a NODE_CALL and the two action labels.
    // check.c makes that the file, the record or spacing, the form, the
    // list and the two labels.
    // Each is a NODE_DUMMY if it is not there, and a label is a NODE_GOTO.
    NODE_TRANSFER,
    NODE_ITEM,                      // an element of a list, the expression or a NODE_CALL of a list

    // Declarations.
    NODE_VARIABLES,                 // a NODE_DECLARED for each
    NODE_ARRAYS,                    // a NODE_SEGMENT for each
    NODE_SEGMENT,                   // a NODE_DECLARED for each array, then the bounds
    NODE_BOUNDS,                    // lower and upper
    NODE_DECLARED,
    NODE_FILES,                     // a NODE_DECLARED for each
    NODE_FORMATS,                   // a NODE_DECLARED for each
    NODE_LISTS,                     // a NODE_PROCEDURE for each, with no parameters
    NODE_SWITCH,                    // the designational expressions
    NODE_PROCEDURE,                 // the body
    NODE_EXTERNAL                   // a procedure whose body is C
} NodeKind;

typedef struct Node
{
    NodeKind kind;
    Type type;                      // of an expression, set by check.c
    TokenKind operator;             // of NODE_UNARY and NODE_BINARY
    SourcePos pos;
    struct Node *kidP;
    struct Node *lastKidP;
    struct Node *nextP;
    int depth;                      // of the nodes under it
    bool inParens;                  // then a name is an expression, not a variable
    const char *textP;              // a name, or a real number as written
    long intValue;
    double realValue;
    const char *stringP;
    size_t stringLength;
    // Of NODE_SLICE, and of NODE_BINARY with TK_JOIN, which puts "bits" bits
    // of its second operand, from bit "from" down, in its first.
    int first;                      // the leftmost bit, 17 to 0
    int from;
    int bits;
    // Of a variable in an asm, the part of the text it is.
    size_t textAt;
    size_t textLength;
    bool isStored;                  // the am1 can store in it
    Symbol *symbolP;
    Scope *scopeP;                  // of a statement or declaration that opens one
    struct Unit *unitP;             // of an actual parameter, the C function passed for it
} Node;

Node *newNode(Compiler *compP, NodeKind kind, SourcePos pos);
void addKid(Node *parentP, Node *kidP);
int countKids(const Node *nodeP);
bool isArithmetic(Type type);
bool isRealType(Type type);
Type widerType(Type leftType, Type rightType);
const char *typeText(Type type);
const char *symbolText(Compiler *compP, const Symbol *symbolP);
void dumpTree(FILE *outP, const Node *nodeP, int depth);

#endif
