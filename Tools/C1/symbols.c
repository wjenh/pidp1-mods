// symbols.c - c1's scopes and the table of interned names.
// A scope is a list of bindings, one per name, so one symbol may be bound in
// two scopes.
// A block-scope extern names the same object as the file-scope declaration.
// Every symbol with linkage is also kept on a per-file list,
// so a later declaration finds an earlier one that is out of sight.
// Lookups are linear within a block's scope, which is small.
// File scope, its tags and the linked symbols are also kept in open-addressed
// maps holding the latest of each name, since every identifier the lexer
// reads looks through file scope, and a header may declare thousands of
// names.

#include <stdlib.h>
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

// An interned name's latest value, open addressed by the name's pointer.
typedef struct NameMap
{
    const char **keysPP;
    void **valuesPP;
    int cap;                    // a power of two, or 0 with none
    int count;
} NameMap;

static Name *gNameTableP[HASH_SIZE];
static Scope gScopes[MAX_DEPTH];
static int gLevel = 0;
static Linked *gLinkedP = NULL;
static NameMap gFileNames;      // file scope's bindings
static NameMap gFileTags;       // file scope's tags
static NameMap gLinkedNames;    // gLinkedP

// Returns the slot nameP holds in a map with room, or the empty slot it
// would take.
static unsigned
mapSlot(const NameMap *mP, const char *nameP)
{
unsigned mask;
unsigned i;

    mask = (unsigned)mP->cap - 1;
    for( i = ((unsigned)((size_t)nameP >> 3) * 2654435761u) & mask; mP->keysPP[i]; i = ((i + 1) & mask) )
    {
        if( mP->keysPP[i] == nameP )
        {
            break;
        }
    }
    return i;
}

// Returns nameP's value in the map, or NULL.
static void *
mapGet(const NameMap *mP, const char *nameP)
{
unsigned i;

    if( mP->cap == 0 )
    {
        return NULL;
    }
    i = mapSlot(mP, nameP);
    return ( mP->keysPP[i]?mP->valuesPP[i]:NULL );
}

// Makes valueP nameP's value in the map, which grows at half full.
static void
mapPut(NameMap *mP, const char *nameP, void *valueP)
{
const char **oldKeysPP;
void **oldValuesPP;
int oldCap;
unsigned i;
int k;

    if( !nameP )
    {
        // Kept on its list alone, where a lookup of no name finds it.
        return;
    }
    if( ((mP->count + 1) * 2) > mP->cap )
    {
        oldKeysPP = mP->keysPP;
        oldValuesPP = mP->valuesPP;
        oldCap = mP->cap;
        mP->cap = ( (mP->cap > 0)?(mP->cap * 2):256 );
        mP->keysPP = calloc((size_t)mP->cap, sizeof(const char *));
        mP->valuesPP = calloc((size_t)mP->cap, sizeof(void *));
        if( !mP->keysPP || !mP->valuesPP )
        {
            diagFatal("out of memory");
        }
        for( k = 0; k < oldCap; k++ )
        {
            if( oldKeysPP[k] )
            {
                i = mapSlot(mP, oldKeysPP[k]);
                mP->keysPP[i] = oldKeysPP[k];
                mP->valuesPP[i] = oldValuesPP[k];
            }
        }
        free(oldKeysPP);
        free(oldValuesPP);
    }
    i = mapSlot(mP, nameP);
    if( !mP->keysPP[i] )
    {
        mP->keysPP[i] = nameP;
        mP->count++;
    }
    mP->valuesPP[i] = valueP;
}

// Empties a map, keeping its room.
static void
mapClear(NameMap *mP)
{
    if( mP->cap > 0 )
    {
        memset(mP->keysPP, 0, (size_t)mP->cap * sizeof(const char *));
    }
    mP->count = 0;
}

// Forgets every scope and linked symbol, for the next translation unit.
// Interned names are kept, since they are only text.
void
symReset(void)
{
    gLevel = 0;
    gScopes[0].ordinaryP = NULL;
    gScopes[0].tagsP = NULL;
    gLinkedP = NULL;
    mapClear(&gFileNames);
    mapClear(&gFileTags);
    mapClear(&gLinkedNames);
}

// Returns the interned copy of the len characters at textP.
// Equal names share one pointer, so names compare with ==.
const char *
symIntern(const char *textP, int len)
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

// Opens a new innermost scope.
void
symPushScope(void)
{
    if( (gLevel + 1) >= MAX_DEPTH )
    {
        diagFatal("blocks nested more than %d deep", MAX_DEPTH);
    }
    gLevel++;
    gScopes[gLevel].ordinaryP = NULL;
    gScopes[gLevel].tagsP = NULL;
}

// Closes the innermost scope.
void
symPopScope(void)
{
    if( gLevel > 0 )
    {
        gLevel--;
    }
}

// Returns the depth of the innermost scope, FILE_SCOPE being 0.
int
symLevel(void)
{
    return gLevel;
}

// Returns the binding of nameP in the scope at level, or NULL.
static Symbol *
symFindIn(int level, const char *nameP)
{
Binding *bP;

    if( (level == 0) && nameP )
    {
        return mapGet(&gFileNames, nameP);
    }
    for( bP = gScopes[level].ordinaryP; bP; bP = bP->nextP )
    {
        if( bP->symP->nameP == nameP )
        {
            return bP->symP;
        }
    }
    return NULL;
}

// Returns the visible ordinary identifier nameP, innermost first, or NULL.
Symbol *
symLookup(const char *nameP)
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

// Returns nameP declared in the innermost scope itself, or NULL.
Symbol *
symLookupCurrent(const char *nameP)
{
    return symFindIn(gLevel, nameP);
}

// Returns the symbol with linkage named nameP declared anywhere in this
// file so far, visible or not, or NULL.
Symbol *
symLookupLinked(const char *nameP)
{
Linked *lP;

    if( nameP )
    {
        return mapGet(&gLinkedNames, nameP);
    }
    for( lP = gLinkedP; lP; lP = lP->nextP )
    {
        if( !lP->symP->nameP )
        {
            return lP->symP;
        }
    }
    return NULL;
}

// Returns a new symbol, not yet bound in any scope.
Symbol *
symNew(const char *nameP, SymKind kind, Type *typeP, SrcLoc loc)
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

// Binds the symbol in the innermost scope.
void
symBind(Symbol *symP)
{
Binding *bP;

    bP = treeAlloc(sizeof(Binding));
    bP->symP = symP;
    bP->nextP = gScopes[gLevel].ordinaryP;
    gScopes[gLevel].ordinaryP = bP;
    if( gLevel == 0 )
    {
        mapPut(&gFileNames, symP->nameP, symP);
    }
}

// Records a symbol with linkage on the file's list.
void
symAddLinked(Symbol *symP)
{
Linked *lP;

    lP = treeAlloc(sizeof(Linked));
    lP->symP = symP;
    lP->nextP = gLinkedP;
    gLinkedP = lP;
    mapPut(&gLinkedNames, symP->nameP, symP);
}

// Returns nonzero when nameP is visible as a typedef name.
// The lexer asks, to tell a TYPE_NAME from an IDENTIFIER.
int
symIsTypedefName(const char *nameP)
{
Symbol *symP;

    symP = symLookup(nameP);
    return ( symP && (symP->kind == SYM_TYPEDEF) );
}

// Returns the tag in the scope at level, or NULL.
static Tag *
symFindTagIn(int level, const char *nameP)
{
TagBinding *bP;

    if( (level == 0) && nameP )
    {
        return mapGet(&gFileTags, nameP);
    }
    for( bP = gScopes[level].tagsP; bP; bP = bP->nextP )
    {
        if( bP->tagP->nameP == nameP )
        {
            return bP->tagP;
        }
    }
    return NULL;
}

// Returns the visible tag nameP, innermost first, or NULL.
Tag *
symLookupTag(const char *nameP)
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

// Returns the tag nameP declared in the innermost scope itself, or NULL.
Tag *
symLookupTagCurrent(const char *nameP)
{
    return symFindTagIn(gLevel, nameP);
}

// Binds a named tag in the innermost scope.
void
symBindTag(Tag *tagP)
{
TagBinding *bP;

    bP = treeAlloc(sizeof(TagBinding));
    bP->tagP = tagP;
    bP->nextP = gScopes[gLevel].tagsP;
    gScopes[gLevel].tagsP = bP;
    if( gLevel == 0 )
    {
        mapPut(&gFileTags, tagP->nameP, tagP);
    }
}
