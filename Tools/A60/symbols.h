// symbols.h - scopes and the names declared in them.

#ifndef _SYMBOLS_H
#define _SYMBOLS_H

#include "tree.h"

Scope *newScope(Compiler *compP, ScopeKind kind, Scope *outerP);
Symbol *findInScope(const Scope *scopeP, const char *nameP);
Symbol *findSymbol(const Scope *scopeP, const char *nameP);
Symbol *findCaseless(const Scope *scopeP, const char *nameP);
Symbol *findInnerLabel(const Scope *scopeP, const char *nameP);
Symbol *addSymbol(Compiler *compP, Scope *scopeP, const char *nameP, SymbolKind kind, Type type, SourcePos pos);
Symbol *declareSymbol(Compiler *compP, Scope *scopeP, const char *nameP, SymbolKind kind, Type type, SourcePos pos);
void dropLast(Scope *outerP, Symbol *symbolP);
void declareEnvironment(Compiler *compP);

#endif
