// symbols.h - the names of a program, and what they stand for.

#ifndef _SYMBOLS_H
#define _SYMBOLS_H

#include "tree.h"

void declarePredeclared(struct Compiler *compP);
void pushScope(struct Compiler *compP);
void popScope(struct Compiler *compP);
Symbol *findSymbol(struct Compiler *compP, const char *nameP);
Symbol *findTokenSymbol(struct Compiler *compP, const struct Token *tokenP);
void undeclareSymbol(struct Compiler *compP, const char *nameP, SourcePos pos);
Symbol *findInScope(struct Compiler *compP, const char *nameP);
Symbol *addSymbol(struct Compiler *compP, const char *nameP, SourcePos pos, SymbolKind kind);
Object *newObject(struct Compiler *compP, const char *nameP, SourcePos pos, Storage storage);
void keepData(struct Compiler *compP, Object *objectP);
Object *findExternal(struct Compiler *compP, const char *nameP);
Object *newExternal(struct Compiler *compP, const char *nameP, SourcePos pos);
Object *newLocal(struct Compiler *compP, struct Routine *routineP, const char *nameP, SourcePos pos,
    Storage storage, int words);
void addGlobal(struct Compiler *compP, const char *nameP, SourcePos pos, Object *objectP, Node *valueP, bool isLiteral);
void linkModules(struct Compiler *compP);
Node *resolveValue(struct Compiler *compP, Node *nodeP);

#endif
