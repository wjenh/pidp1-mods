// lower.h - converts a routine's tree into statements.

#ifndef _LOWER_H
#define _LOWER_H

#include "tree.h"

typedef enum StmtKind
{
    STMT_EVALUATE,                  // the call nodeP, whose value is not used
    STMT_ASSIGN,                    // the assignment nodeP
    STMT_IF,                        // the test nodeP, bodyP and elseP
    STMT_FOR,                       // the assignment startP or NULL, the test nodeP or NULL, the assignment stepP
    STMT_LOOP,                      // the test nodeP or NULL, and a false test ends the loop
    STMT_SWITCH,                    // the value nodeP and casesP
    STMT_BREAK,
    STMT_GOTO,                      // the label with this number
    STMT_LABEL,
    STMT_RETURN,                    // nodeP or NULL
    STMT_COMMENT,
    STMT_ENABLE,                    // the handler in the NODE_ENABLE nodeP is established, with its vector objectP
    STMT_DISABLE,                   // that handler is no longer established
    STMT_INSTRUCTIONS               // the am1 in partsP, for the node nodeP
} StmtKind;

// The values of one part of a switch.
typedef struct SwitchCase
{
    int *valuesP;
    int count;
    bool isDefault;
    struct Stmt *bodyP;
    struct SwitchCase *nextP;
} SwitchCase;

typedef struct Stmt
{
    StmtKind kind;
    Node *nodeP;
    Object *objectP;
    Node *startP;
    Node *stepP;
    bool testsLast;
    int number;
    const char *textP;
    Am1Part *partsP;
    SwitchCase *casesP;
    struct Stmt *bodyP;
    struct Stmt *elseP;
    struct Stmt *nextP;
} Stmt;

void lowerProgram(struct Compiler *compP);

#endif
