// symbols.c - c1's scopes and the table of interned names.
// A scope is a list of bindings, one per name, so one symbol may be bound in
// two scopes.
// A block-scope extern names the same object as the file-scope declaration.
// Every symbol with linkage is also kept on a per-file list,
// so a later declaration finds an earlier one that is out of sight.
// Lookups are linear within a scope; a scope is small, and file scope is
// searched once per name.

#include <string.h>

#include "symbols.h"

#define HASH_SIZE 1024
#define MAX_DEPTH 256

typedef struct Binding
{
    Symbol *symP;
    struct Binding *nextP;
} Binding;

typedef struct TagBinding
{
    Tag *tagP;
    struct TagBinding *nextP;
} TagBinding;

typedef struct Scope
{
    Binding *ordinaryP;
    TagBinding *tagsP;
} Scope;

typedef struct Name
{
    char *textP;
    struct Name *nextP;
} Name;

typedef struct Linked
{
    Symbol *symP;
    struct Linked *nextP;
} Linked;

static Name *gNameTableP[HASH_SIZE];
static Scope gScopes[MAX_DEPTH];
static int gLevel = 0;
static Linked *gLinkedP = NULL;

// Forget every scope and linked symbol, for the next translation unit.
// Interned names are kept; they are only text.
void symReset(void)
{
    gLevel = 0;
    gScopes[0].ordinaryP = NULL;
    gScopes[0].tagsP = NULL;
    gLinkedP = NULL;
}

// The interned copy of the len characters at textP.
// Equal names share one pointer, so names compare with ==.
const char *symIntern(const char *textP, int len)
{
    unsigned int hash;
    int i;
    Name *nP;

    hash = 0;
    for( i = 0; i < len; i++ )
    {
        hash = ((hash * 31) + (unsigned char)textP[i]);
    }
    hash = (hash % HASH_SIZE);
    for( nP = gNameTableP[hash]; nP; nP = nP->nextP )
    {
        if( (strncmp(nP->textP, textP, (size_t)len) == 0) && (nP->textP[len] == '\0') )
        {
            return nP->textP;
        }
    }
    nP = treeAlloc(sizeof(Name));
    nP->textP = treeAlloc((size_t)len + 1);
    memcpy(nP->textP, textP, (size_t)len);
    nP->textP[len] = '\0';
    nP->nextP = gNameTableP[hash];
    gNameTableP[hash] = nP;
    return nP->textP;
}

// Open a new innermost scope.
void symPushScope(void)
{
    if( (gLevel + 1) >= MAX_DEPTH )
    {
        diagFatal("blocks nested more than %d deep", MAX_DEPTH);
    }
    gLevel++;
    gScopes[gLevel].ordinaryP = NULL;
    gScopes[gLevel].tagsP = NULL;
}

// Close the innermost scope.
void symPopScope(void)
{
    if( gLevel > 0 )
    {
        gLevel--;
    }
}

// The depth of the innermost scope; FILE_SCOPE is 0.
int symLevel(void)
{
    return gLevel;
}

// The binding of nameP in the scope at level, or NULL.
static Symbol *symFindIn(int level, const char *nameP)
{
    Binding *bP;

    for( bP = gScopes[level].ordinaryP; bP; bP = bP->nextP )
    {
        if( bP->symP->nameP == nameP )
        {
            return bP->symP;
        }
    }
    return NULL;
}

// The visible ordinary identifier nameP, innermost first, or NULL.
Symbol *symLookup(const char *nameP)
{
    int level;
    Symbol *symP;

    for( level = gLevel; level >= 0; level-- )
    {
        symP = symFindIn(level, nameP);
        if( symP )
        {
            return symP;
        }
    }
    return NULL;
}

// nameP declared in the innermost scope itself, or NULL.
Symbol *symLookupCurrent(const char *nameP)
{
    return symFindIn(gLevel, nameP);
}

// The symbol with linkage named nameP declared anywhere in this file so
// far, visible or not, or NULL.
Symbol *symLookupLinked(const char *nameP)
{
    Linked *lP;

    for( lP = gLinkedP; lP; lP = lP->nextP )
    {
        if( lP->symP->nameP == nameP )
        {
            return lP->symP;
        }
    }
    return NULL;
}

// A new symbol, not yet bound in any scope.
Symbol *symNew(const char *nameP, SymKind kind, Type *typeP, SrcLoc loc)
{
    Symbol *symP;

    symP = treeAlloc(sizeof(Symbol));
    symP->nameP = nameP;
    symP->kind = kind;
    symP->typeP = typeP;
    symP->loc = loc;
    symP->scopeLevel = gLevel;
    return symP;
}

// Bind the symbol in the innermost scope.
void symBind(Symbol *symP)
{
    Binding *bP;

    bP = treeAlloc(sizeof(Binding));
    bP->symP = symP;
    bP->nextP = gScopes[gLevel].ordinaryP;
    gScopes[gLevel].ordinaryP = bP;
}

// Record a symbol with linkage on the file's list.
void symAddLinked(Symbol *symP)
{
    Linked *lP;

    lP = treeAlloc(sizeof(Linked));
    lP->symP = symP;
    lP->nextP = gLinkedP;
    gLinkedP = lP;
}

// Nonzero when nameP is visible as a typedef name; the lexer asks, to tell
// a TYPE_NAME from an IDENTIFIER.
int symIsTypedefName(const char *nameP)
{
    Symbol *symP;

    symP = symLookup(nameP);
    return ( symP && (symP->kind == SYM_TYPEDEF) );
}

// The tag in the scope at level, or NULL.
static Tag *symFindTagIn(int level, const char *nameP)
{
    TagBinding *bP;

    for( bP = gScopes[level].tagsP; bP; bP = bP->nextP )
    {
        if( bP->tagP->nameP == nameP )
        {
            return bP->tagP;
        }
    }
    return NULL;
}

// The visible tag nameP, innermost first, or NULL.
Tag *symLookupTag(const char *nameP)
{
    int level;
    Tag *tagP;

    for( level = gLevel; level >= 0; level-- )
    {
        tagP = symFindTagIn(level, nameP);
        if( tagP )
        {
            return tagP;
        }
    }
    return NULL;
}

// The tag nameP declared in the innermost scope itself, or NULL.
Tag *symLookupTagCurrent(const char *nameP)
{
    return symFindTagIn(gLevel, nameP);
}

// Bind a named tag in the innermost scope.
void symBindTag(Tag *tagP)
{
    TagBinding *bP;

    bP = treeAlloc(sizeof(TagBinding));
    bP->tagP = tagP;
    bP->nextP = gScopes[gLevel].tagsP;
    gScopes[gLevel].tagsP = bP;
}
