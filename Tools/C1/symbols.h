// symbols.h - c1's scopes and symbols.
// Each scope holds ordinary identifiers and tags.
// Names are interned in one table.

#ifndef SYMBOLS_H
#define SYMBOLS_H

#include "diag.h"
#include "targetarith.h"
#include "types.h"
#include "tree.h"

// Storage classes, as written.
enum
{
    SC_NONE,
    SC_TYPEDEF,
    SC_EXTERN,
    SC_STATIC,
    SC_AUTO,
    SC_REGISTER
};

// Linkage.
enum
{
    LINK_NONE,
    LINK_INTERNAL,
    LINK_EXTERNAL
};

typedef enum SymKind
{
    SYM_VAR,
    SYM_FUNC,
    SYM_TYPEDEF,
    SYM_ENUMCONST
} SymKind;

struct Symbol
{
    const char *nameP;
    SymKind kind;
    Type *typeP;
    int storage;
    int linkage;
    int isParam;
    int scopeLevel;         // 0 for file scope
    SrcLoc loc;
    int defined;            // a function body, or an object's initializer
    int addressTaken;
    int used;
    TaBits enumBits;        // an enumeration constant's value, as an int
    Node *initP;
    int endChecked;         // the end-of-file checks have seen it
    int paramIndex;         // a parameter's position, from 1
    const char *asmNameP;   // the am1 symbol the code generator gave it
    int mayNegZero;         // a local may hold -0, by negzero.c's -0 pass
    int onesMay;            // ... an unsigned local's word may be all ones
    SrcLoc defLoc;          // a file-scope object's defining declaration,
                            // where #pragma bank pins it, fileP NULL if none
    int isInline;           // a function some declaration calls inline
    int externDecl;         // ... and a file-scope one with extern, or
                            // without inline, makes its definition external
    int inlineDef;          // its definition is an inline definition, local
                            // to this file (C99 6.7.4p7), set at file's end
    int inlineChecked;      // the end-of-file inline checks have seen it
    int isComplit;          // the unnamed object of a compound literal
    int blockWord;          // its first word in its recursive function's
                            // activation block, from 1, or 0 for a variable
                            // with a frame word
};

#define FILE_SCOPE 0

void symReset(void);
const char *symIntern(const char *textP, int len);
void symPushScope(void);
void symPopScope(void);
int symLevel(void);
Symbol *symLookup(const char *nameP);
Symbol *symLookupCurrent(const char *nameP);
Symbol *symLookupLinked(const char *nameP);
Symbol *symNew(const char *nameP, SymKind kind, Type *typeP, SrcLoc loc);
void symBind(Symbol *symP);
void symAddLinked(Symbol *symP);
int symIsTypedefName(const char *nameP);
Tag *symLookupTag(const char *nameP);
Tag *symLookupTagCurrent(const char *nameP);
void symBindTag(Tag *tagP);

#endif
