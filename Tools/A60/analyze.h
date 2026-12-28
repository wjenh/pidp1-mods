// analyze.h - what must be known of a whole program before it is written.

#ifndef _ANALYZE_H
#define _ANALYZE_H

#include <stdio.h>

#include "tree.h"

// The value of a constant expression.
// The type is TYPE_ERROR when the expression is not constant.
typedef struct Constant
{
    Type type;
    long intValue;                  // of an integer, or a Boolean's 0 or 1
    double realValue;
} Constant;

typedef struct LabelList
{
    Symbol *labelP;
    struct LabelList *nextP;
} LabelList;

typedef struct UseList
{
    Symbol *symbolP;
    struct UseList *nextP;
} UseList;

// How a formal parameter by name is passed.
typedef enum PassForm
{
    FORM_VALUE,
    FORM_ADDRESS,
    FORM_VALUE_THUNK,               // a function that gives the value
    FORM_ADDRESS_THUNK,             // a function that gives the variable's address
    FORM_REFERENCE,                 // the same, with the type of what is there
    FORM_LABEL,                     // a landing and a label's number
    FORM_LABEL_THUNK                // a function that gives them
} PassForm;

// The formal parameters by name that are passed on to each other whole.
// They have one form, and one C type for their functions, which no other
// class has, so c1 sees no recursion that is not there.
// Procedures, switches and labels by name have classes too.
typedef struct NameClass
{
    struct NameClass *parentP;      // the class this one was joined to, or NULL
    int number;
    SymbolKind kind;
    Type type;
    PassForm form;
    bool isAssigned;
    bool hasVariable;               // some actual is a simple variable
    bool hasConstant;
    bool hasElement;                // some actual is an array's element
    bool hasOther;                  // some actual is anything else
    bool isMixed;                   // a reference to variables of both arithmetic types
    bool hasSideEffects;            // calling one of its functions can change something
    bool isBoxed;                   // a procedure that takes one of the same class
    bool isVisited;                 // by the search for that
    bool isOpen;                    // that search has not left it yet
    bool isWritten;                 // its C type is written
    Scope *prototypeP;              // of a procedure, its parameters
    const Node *callP;              // of a procedure, some call of it, or NULL
    struct UnitList *unitsP;        // the functions passed for it
} NameClass;

// What a C function calls, one function or any of a class.
typedef struct CallEdge
{
    struct Unit *unitP;
    NameClass *classP;
    struct CallEdge *nextP;
} CallEdge;

typedef enum UnitKind
{
    UNIT_PROGRAM,
    UNIT_PROCEDURE,
    UNIT_ADAPTER,                   // a procedure in the form a formal one has
    UNIT_SWITCH,
    UNIT_SWITCH_ADAPTER,
    UNIT_THUNK
} UnitKind;

// A C function.
typedef struct Unit
{
    UnitKind kind;
    int number;                     // of a thunk
    Symbol *symbolP;                // the procedure or switch
    Symbol *homeP;                  // the procedure whose variables it uses directly, or NULL
    Node *nodeP;                    // the declaration, or a thunk's actual parameter
    NameClass *classP;              // of a function that is passed
    CallEdge *callsP;
    bool hasSideEffects;            // calling it can change something its caller sees
    bool isRecursive;
    bool hasActivation;             // its variables are on the stack
    bool hasValueArrays;
    bool hasTransfers;              // it has a READ or WRITE
    bool isMismatched;              // an adapter whose procedure has other parameters, a fault to call
    LabelList *landingsP;           // its labels that other functions go to
    int mark;                       // the last search that reached it
    bool inBreak;                   // an interrupt procedure, or something one leads to
    UseList *usesP;                 // the variables it uses, if there are interrupt procedures
    const char *refusedP;           // the first thing in it that no break can do, or NULL
    SourcePos refusedPos;
    struct Unit *nextP;
} Unit;

typedef struct UnitList
{
    Unit *unitP;
    struct UnitList *nextP;
} UnitList;

void analyzeProgram(Compiler *compP, Node *programP);
void dumpCalls(FILE *outP, const Compiler *compP);
Constant constantValue(const Node *nodeP);
long roundReal(double value);
Symbol *ownerOf(const Symbol *symbolP);
Symbol *activationOf(Symbol *procedureP);
NameClass *classOf(const Symbol *formalP);
Symbol *firstFormal(const Symbol *procedureP);
bool isPassedOn(const Node *actualP, const Symbol *formalP);
bool isByName(const Symbol *symbolP);
bool isVariableNode(const Node *nodeP);
bool hasEffects(const Node *nodeP);
LabelList *reachableLabels(Compiler *compP, const Node *nodeP);

#endif
