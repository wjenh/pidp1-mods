// parse.h - parses modules, blocks and expressions into trees.

#ifndef _PARSE_H
#define _PARSE_H

#include "machine.h"
#include "tree.h"

void parseModules(struct Compiler *compP, struct SourceFile *fileP);
Node *parseExpression(struct Compiler *compP);
Node *parseValue(struct Compiler *compP);
Node *asValue(struct Compiler *compP, Node *nodeP);
void parseActuals(struct Compiler *compP, Actuals *actualsP);
Node *parseOperands(struct Compiler *compP, int *countP);
Node *makeCall(struct Compiler *compP, SourcePos pos, Node *addressP, Node *actualsP, bool isNoValue);
Node *makeLibraryCall(struct Compiler *compP, SourcePos pos, const char *nameP, Node *actualsP);
InitItem *newItem(struct Compiler *compP, Node *valueP, InitItem *groupP, int count);
bool isControl(int code);
bool isOperator(int code);
bool parseNumber(struct Compiler *compP, int *numberP);
InitItem *parseItems(struct Compiler *compP, bool isPermanent, int *wordsP);
bool acceptToken(struct Compiler *compP, int code);
bool expectToken(struct Compiler *compP, int code);
const char *expectName(struct Compiler *compP, SourcePos *posP);
void syntaxError(struct Compiler *compP, const char *wantedP);
void recover(struct Compiler *compP);
void skipList(struct Compiler *compP);
void checkLevel(struct Compiler *compP, SourcePos pos, const Symbol *symbolP, const Node *nodeP);
void closeScope(struct Compiler *compP);

#endif
