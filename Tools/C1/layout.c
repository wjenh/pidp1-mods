// layout.c - c1's storage.
// It lays out every function's static frame, the program's data and its
// string literals, and writes them as am1 source.
//
// A function numbered n has these frame words, placed after its code:
// - F<n>r, the return address
// - F<n>p1.., its parameters, stored by the caller
// - F<n>a1.., its automatic variables, an array taking as many words as it
//   needs
// - F<n>t1.., the generator's temporaries
// A recursive function's frame ends at the label F<n>z, which the recursion
// stack's save and restore name.
// Above -O0, words never live at once share a slot (frames.c).
// The frame is then its slots, several labels to a word, every name the
// code uses unchanged.
// A long parameter is a block of two words, as a long object is, its high
// word first.
// A run-time library function's parameters are __<name>_p1.., named in its
// am1 source.
// A static local is S<k>, a string literal Str<k>.
// A static local, a parameter and an automatic that is a C variable carry
// its C name after the number, as in S1_a, F1p1_n and F1a1_textP.
// Every name the generator makes is one of these forms, c_name,
// cs<file>_name or a run-time __name, so none can meet another or an am1
// keyword.
//
// Every object starts on a word.
// A char that is not in an array has a separate word and holds its value in
// the low half, so its byte address is twice its word address plus 1 and a
// whole-word load reads its value.
// An array of char packs two to a word, the first in the high half, as
// am1's ascii directive does.
//
// A struct or union starts on a word, its members at the offsets types.c
// gives them.
// Adjacent char members share a word, the first in the high half.
// A struct parameter is a block of the frame, and a function returning a
// struct has the word F<n>p0 for the result's address.
// A function with variable arguments has one more parameter word after its
// declared ones, F<n>p<k+1> for k parameters, holding the word address of
// the variable arguments, which its caller keeps in its frame.
//
// Data goes in two runs.
// The initialized words, whose values come from the tape, lie between
// __idata and __eidata, and the uninitialized ones between __bss and
// __ebss, which the start-up code zeroes, as C requires.
// Under -restartable a copy of the initialized words follows at __icopy,
// from which the start-up code restores them.

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "fiodec.h"
#include "gen.h"
#include "sizes.h"
#include "t340lit.h"
#include "types.h"

// What a string literal's words are.
#define STR_ASCII 0         // ASCII, two chars a word, zero-ended
#define STR_FIODEC 1        // a __fiodec block, packed by fiodec.c
#define STR_TYPE340 2       // a __type340 block, packed by t340lit.c

// A string literal the program uses, and its label.
// It is an ASCII one, or a __fiodec or __type340 block, whose text is
// packed by that kind's rules.
// An ASCII literal whose text ends another's is that one's tail, with rootP
// the literal whose words hold it and offset the chars before it there.
typedef struct StrEntry
{
    StrLit *strP;
    const char *labelP;
    int packed;                 // STR_ASCII, STR_FIODEC or STR_TYPE340
    int index;                  // its place in the list, from 0
    struct StrEntry *rootP;     // NULL when it has its words
    int offset;
    struct StrEntry *tailsP;    // the literals the merge made its tails,
    struct StrEntry *lastTailP; // in the list's order, where one given its
    struct StrEntry *nextTailP; // words again stays, its rootP NULL
    struct StrEntry *nextP;
} StrEntry;

static int gStaticCount = 0;
static DataInfo *gStaticsP = NULL;
static DataInfo *gStaticTailP = NULL;
static int gStringCount = 0;
static int gFiodecCount = 0;
static int gType340Count = 0;
static int gDataQuiet = 0;      // dataWords reports no error, for the
                                // words made early for the string tails
static StrEntry *gStringsP = NULL;
static StrEntry *gStringTailP = NULL;
// The list again, by index, and open addressed by literal and by label, so
// a program of thousands of literals finds one without a walk.
static StrEntry **gStrByIndexPP = NULL;
static int gStrEntries = 0;
static int gStrByIndexCap = 0;
static StrEntry **gStrByLitPP = NULL;
static StrEntry **gStrByLabelPP = NULL;
static int gStrHashCap = 0;     // a power of two, or 0 with none

static const char *stringEntry(StrLit *strP, int packed);
static void writeStringText(FILE *outP, StrLit *strP);
static void writeStringEntry(FILE *outP, StrEntry *eP);
static int stringWords(StrEntry *eP);

// Returns a name from a format and two numbers, in the compiler's memory.
static const char *
makeName(const char *fmtP, int a, int b)
{
char *nameP;

    nameP = treeAlloc(48);
    snprintf(nameP, 48, fmtP, a, b);
    return nameP;
}

// Returns nonzero when textP is a C identifier, not one of the phrases
// layoutBlock is given for words with no C name ("a call's result").
static int
isCName(const char *textP)
{
const char *pP;

    if( !textP || !(isalpha((unsigned char)textP[0]) || (textP[0] == '_')) )
    {
        return 0;
    }
    for( pP = textP + 1; *pP; pP++ )
    {
        if( !(isalnum((unsigned char)*pP) || (*pP == '_')) )
        {
            return 0;
        }
    }
    return 1;
}

// Returns nonzero when pP is where a label c1 numbers ends, either at its
// end or at the C name put after the number of a function's static (S1_a),
// a parameter (F1p1_n) or an automatic (F1a1_textP).
// Every test of such a label's shape reads its number and then asks this.
int
layoutNameTail(const char *pP)
{
    return ( (*pP == '\0') || ((*pP == '_') && isCName(pP + 1)) );
}

// Returns the label of a frame word, F<number><part><index>, with the C
// name after it when it has one, so the listing names the variable
// wherever it is used.
// The number comes first, so every label is unique and every match on its
// F<n> prefix holds.
static const char *
frameLabel(int number, char part, int index, const char *cNameP)
{
char *nameP;
size_t size;

    if( !isCName(cNameP) )
    {
        return makeName((part == 'p')?"F%dp%d":"F%da%d", number, index);
    }
    size = strlen(cNameP) + 48;
    nameP = treeAlloc(size);
    snprintf(nameP, size, "F%d%c%d_%s", number, part, index, cNameP);
    return nameP;
}

// Returns the label of parameter index of fnP's frame, F<n>p<k> and its C
// name.
// Index 0, a struct result's address, and paramCount + 1, the variable
// arguments' address, have no C name.
const char *
layoutParamWord(FuncInfo *fnP, int index)
{
Param *pP;
int i;

    pP = ( fnP->defP?fnP->defP->typeP->paramsP:NULL );
    for( i = 1; pP && (i < index); i++ )
    {
        pP = pP->nextP;
    }
    return frameLabel(fnP->number, 'p', index, ((index >= 1) && (index <= fnP->paramCount) && pP)?pP->nameP:NULL);
}

// Returns the label of automatic block index, from 1, of fnP's frame,
// F<n>a<k>, with the C name when the block is a variable's.
const char *
layoutLocalWord(FuncInfo *fnP, int index)
{
    return frameLabel(fnP->number, 'a', index, fnP->localNamesPP[index - 1]);
}

// Returns the words an object of the type takes, its chars two to a word,
// at least one.
int
layoutWords(Type *typeP)
{
int size;

    size = typeSize(typeP);
    if( size < 2 )
    {
        return 1;
    }
    return ( (size + 1) / 2 );
}

// Returns the am1 word of parameter index of fnP.
const char *
layoutParam(FuncInfo *fnP, int index)
{
char *nameP;
size_t size;

    if( fnP->runtimeFileP )
    {
        size = strlen(fnP->nameP) + 32;
        nameP = treeAlloc(size);
        snprintf(nameP, size, "__%s_p%d", fnP->nameP, index);
        return nameP;
    }
    return layoutParamWord(fnP, index);
}

// Returns the am1 word of temporary index of fnP.
// The frame grows to hold it.
const char *
layoutTemp(FuncInfo *fnP, int index)
{
    if( index > fnP->tempCount )
    {
        fnP->tempCount = index;
    }
    return makeName("F%dt%d", fnP->number, index);
}

// Returns a new automatic block of fnP's frame, F<n>a<k>, of words words.
// commentP names it in the listing, and a variable's C name, given as
// commentP, is also put on its label (layoutLocalWord).
const char *
layoutBlock(FuncInfo *fnP, int words, const char *commentP)
{
    if( fnP->localCount >= fnP->localCap )
    {
        fnP->localCap = (fnP->localCap * 2) + 8;
        fnP->localNamesPP = realloc(fnP->localNamesPP, (fnP->localCap * sizeof(const char *)));
        fnP->localWordsP = realloc(fnP->localWordsP, (fnP->localCap * sizeof(int)));
        if( !fnP->localNamesPP || !fnP->localWordsP )
        {
            diagFatal("out of memory");
        }
    }
    fnP->localNamesPP[fnP->localCount] = commentP;
    fnP->localWordsP[fnP->localCount] = words;
    fnP->localCount++;
    return layoutLocalWord(fnP, fnP->localCount);
}

// Returns the am1 word of a variable named in fnP's body.
// It is its parameter word, or block for a struct, a new automatic word,
// or block for an array or a struct, on first use, or the label of a
// variable with linkage.
// A static local must already have its S<k> (layoutStaticLocal).
const char *
layoutName(FuncInfo *fnP, Symbol *symP)
{
    if( symP->asmNameP )
    {
        return symP->asmNameP;
    }
    if( symP->isParam )
    {
        symP->asmNameP = layoutParam(fnP, symP->paramIndex);
    }
    else if( progIsStatic(symP) )
    {
        symP->asmNameP = progSymLabel(symP, fnP->fileIndex);
        return symP->asmNameP;
    }
    else
    {
        // A variable moved to its activation block is reached only through
        // the block's base.
        // A parameter keeps its frame word, the caller's store copied from
        // it at the entry.
        if( symP->blockWord > 0 )
        {
            diagError(symP->loc, "internal error: '%s' is in its activation block, but its frame word is named", symP->nameP);
        }
        symP->asmNameP = layoutBlock(fnP, layoutWords(symP->typeP), symP->nameP);
    }
    layoutNameAs(fnP, symP, symP->asmNameP);
    return symP->asmNameP;
}

// Names symP by the frame word wordP of fnP, and keeps the pair, so
// layoutResetFunction forgets it and layoutRestoreNames names it again.
// symP is a variable of fnP, or a parameter of a callee inlined in fnP,
// named by a word of fnP's frame.
void
layoutNameAs(FuncInfo *fnP, Symbol *symP, const char *wordP)
{
    symP->asmNameP = wordP;
    if( fnP->namedCount >= fnP->namedCap )
    {
        fnP->namedCap = (fnP->namedCap * 2) + 16;
        fnP->namedPP = realloc(fnP->namedPP, (fnP->namedCap * sizeof(Symbol *)));
        fnP->namedWordsPP = realloc(fnP->namedWordsPP, (fnP->namedCap * sizeof(const char *)));
        fnP->namedInlinedP = realloc(fnP->namedInlinedP, (size_t)fnP->namedCap);
        if( !fnP->namedPP || !fnP->namedWordsPP || !fnP->namedInlinedP )
        {
            diagFatal("out of memory");
        }
    }
    fnP->namedPP[fnP->namedCount] = symP;
    fnP->namedWordsPP[fnP->namedCount] = wordP;
    fnP->namedInlinedP[fnP->namedCount] = 0;
    fnP->namedCount++;
}

// Marks fnP's names from from on as an inlined callee's, whose warnings fnP
// leaves to the callee's code.
void
layoutMarkInlined(FuncInfo *fnP, int from)
{
int i;

    for( i = from; i < fnP->namedCount; i++ )
    {
        fnP->namedInlinedP[i] = 1;
    }
}

// Forgets fnP's frame, so its code can be generated again from the start
// and name the same words in the same order.
void
layoutResetFunction(FuncInfo *fnP)
{
int i;

    for( i = 0; i < fnP->namedCount; i++ )
    {
        fnP->namedPP[i]->asmNameP = NULL;
    }
    fnP->namedCount = 0;
    fnP->localCount = 0;
    fnP->tempCount = 0;
    fnP->frameSlots = 0;
    fnP->slotsP = NULL;
    fnP->slotCount = 0;
    fnP->inlineOwnerCount = 0;
}

// Forgets the frame words fnP's symbols are named by, keeping its frame.
// The twin generated from the same definition at the other level names its
// words.
void
layoutForgetNames(FuncInfo *fnP)
{
int i;

    for( i = 0; i < fnP->namedCount; i++ )
    {
        fnP->namedPP[i]->asmNameP = NULL;
    }
}

// Names fnP's frame words by its symbols again, after its twin's
// generation named the twin's.
// The passes on the IR read a variable's word from its symbol, and genAll
// runs them after every function is generated.
void
layoutRestoreNames(FuncInfo *fnP)
{
int i;

    for( i = 0; i < fnP->namedCount; i++ )
    {
        fnP->namedPP[i]->asmNameP = fnP->namedWordsPP[i];
    }
}

// Returns the words of fnP's frame, as layoutWriteFrame writes it.
int
layoutFrameWords(FuncInfo *fnP)
{
Param *pP;
int words;
int i;

    if( fnP->frameSlots > 0 )
    {
        words = fnP->frameSlots;
    }
    else
    {
        words = 1;
        if( typeIsStructOrUnion(fnP->defP->typeP->baseP) )
        {
            words++;
        }
        pP = fnP->defP->typeP->paramsP;
        for( i = 1; i <= fnP->paramCount; i++ )
        {
            words += pP?layoutWords(pP->typeP):1;
            pP = pP?pP->nextP:NULL;
        }
        if( fnP->defP->typeP->isVariadic )
        {
            words++;
        }
        for( i = 0; i < fnP->localCount; i++ )
        {
            words += (fnP->localWordsP[i] > 0)?fnP->localWordsP[i]:1;
        }
        words += fnP->tempCount;
    }
    if( fnP->recursive && fnP->addrTaken )
    {
        // layoutWriteFrame puts the pointer entry's words after F<n>z.
        words++;
        if( typeIsStructOrUnion(fnP->defP->typeP->baseP) )
        {
            words += 1 + layoutWords(fnP->defP->typeP->baseP);
        }
    }
    return words;
}

// Returns nonzero when objects of the type are ones c1 lays out and
// generates.
// They are an integer, a floating type, a pointer, and arrays, structs and
// unions made of them.
int
layoutSupported(Type *typeP)
{
Member *mP;

    typeP = typeUnqualified(typeP);
    switch( typeP->kind )
    {
    case TY_ARRAY:
        return layoutSupported(typeP->baseP);
    case TY_STRUCT:
    case TY_UNION:
        if( !typeIsComplete(typeP) )
        {
            return 0;
        }
        for( mP = typeP->tagP->membersP; mP; mP = mP->nextP )
        {
            if( !layoutSupported(mP->typeP) )
            {
                return 0;
            }
        }
        return 1;
    case TY_POINTER:
        return 1;
    default:
        return ( typeIsInteger(typeP) || typeIsFloating(typeP) );
    }
}

// Returns the label of a string literal, Str<k>, the same for every use of
// one literal.
const char *
layoutString(StrLit *strP)
{
    return stringEntry(strP, STR_ASCII);
}

// Returns the label of a __fiodec literal, Fio<k>, the same for every use
// of one text.
const char *
layoutFiodec(StrLit *strP)
{
    return stringEntry(strP, STR_FIODEC);
}

// Returns the label of a __type340 literal's block, T3<k>, the same for
// every use of one text.
const char *
layoutType340(StrLit *strP)
{
    return stringEntry(strP, STR_TYPE340);
}

// Returns the slot in gStrByLitPP holding a literal's entry, or the empty
// one it would take.
static unsigned
litSlot(const StrLit *strP, int packed)
{
unsigned mask;
unsigned i;
StrEntry *eP;

    mask = (unsigned)gStrHashCap - 1;
    i = ( (((unsigned)((size_t)strP >> 3) * 2654435761u) ^ (unsigned)packed) & mask );
    while( (eP = gStrByLitPP[i]) && !((eP->strP == strP) && (eP->packed == packed)) )
    {
        i = ((i + 1) & mask);
    }
    return i;
}

// Returns the slot in gStrByLabelPP holding a label's entry, or the empty
// one it would take.
static unsigned
labelSlot(const char *labelP)
{
unsigned mask;
unsigned i;

    mask = (unsigned)gStrHashCap - 1;
    for( i = (progTextHash(labelP) & mask); gStrByLabelPP[i]; i = ((i + 1) & mask) )
    {
        if( strcmp(gStrByLabelPP[i]->labelP, labelP) == 0 )
        {
            break;
        }
    }
    return i;
}

// Returns the entry of a literal of either kind, or NULL before its first
// use.
static StrEntry *
entryOf(const StrLit *strP, int packed)
{
    return ( (gStrHashCap > 0)?gStrByLitPP[litSlot(strP, packed)]:NULL );
}

// Returns the entry labeled labelP, or NULL when there is none.
static StrEntry *
entryLabeled(const char *labelP)
{
    return ( (gStrHashCap > 0)?gStrByLabelPP[labelSlot(labelP)]:NULL );
}

// Adds an entry to the index and the hashes, which grow at half full.
static void
entryIndex(StrEntry *eP)
{
int k;

    if( gStrEntries >= gStrByIndexCap )
    {
        gStrByIndexCap = (gStrByIndexCap * 2) + 64;
        gStrByIndexPP = realloc(gStrByIndexPP, (size_t)gStrByIndexCap * sizeof(StrEntry *));
        if( !gStrByIndexPP )
        {
            diagFatal("out of memory");
        }
    }
    eP->index = gStrEntries;
    gStrByIndexPP[gStrEntries++] = eP;
    if( (gStrEntries * 2) > gStrHashCap )
    {
        free(gStrByLitPP);
        free(gStrByLabelPP);
        gStrHashCap = ( (gStrHashCap > 0)?(gStrHashCap * 2):64 );
        gStrByLitPP = calloc((size_t)gStrHashCap, sizeof(StrEntry *));
        gStrByLabelPP = calloc((size_t)gStrHashCap, sizeof(StrEntry *));
        if( !gStrByLitPP || !gStrByLabelPP )
        {
            diagFatal("out of memory");
        }
        for( k = 0; k < gStrEntries; k++ )
        {
            gStrByLitPP[litSlot(gStrByIndexPP[k]->strP, gStrByIndexPP[k]->packed)] = gStrByIndexPP[k];
            gStrByLabelPP[labelSlot(gStrByIndexPP[k]->labelP)] = gStrByIndexPP[k];
        }
        return;
    }
    gStrByLitPP[litSlot(eP->strP, eP->packed)] = eP;
    gStrByLabelPP[labelSlot(eP->labelP)] = eP;
}

// Returns the label of a literal of either kind, added to the list at its
// first use.
static const char *
stringEntry(StrLit *strP, int packed)
{
StrEntry *eP;

    eP = entryOf(strP, packed);
    if( eP )
    {
        return eP->labelP;
    }
    eP = treeAlloc(sizeof(StrEntry));
    eP->strP = strP;
    eP->packed = packed;
    if( packed == STR_FIODEC )
    {
        gFiodecCount++;
        eP->labelP = makeName("Fio%d", gFiodecCount, 0);
    }
    else if( packed == STR_TYPE340 )
    {
        gType340Count++;
        eP->labelP = makeName("T3%d", gType340Count, 0);
    }
    else
    {
        gStringCount++;
        eP->labelP = makeName("Str%d", gStringCount, 0);
    }
    if( gStringTailP )
    {
        gStringTailP->nextP = eP;
    }
    else
    {
        gStringsP = eP;
    }
    gStringTailP = eP;
    entryIndex(eP);
    return eP->labelP;
}

// Writes a string literal's byte address as am1 text, Str<k>*2.
// Once layoutStringsMerge makes its words another's tail, it is that one's
// address and the chars before it.
void
layoutStringAddr(StrLit *strP, char *textP, size_t size)
{
StrEntry *eP;
const char *labelP;

    labelP = layoutString(strP);
    eP = entryOf(strP, 0);
    if( eP->rootP )
    {
        if( (eP->offset + gGenStrTailOffByOne) > 0 )
        {
            snprintf(textP, size, "%s*2+0%o", eP->rootP->labelP, (eP->offset + gGenStrTailOffByOne));
        }
        else
        {
            snprintf(textP, size, "%s*2", eP->rootP->labelP);
        }
        return;
    }
    snprintf(textP, size, "%s*2", labelP);
}

// Returns nonzero when the chars of aP end those of bP, the zero ending
// both.
static int
textEnds(const StrLit *aP, const StrLit *bP)
{
    if( aP->len > bP->len )
    {
        return 0;
    }
    return ( memcmp(aP->charsP, (bP->charsP + (bP->len - aP->len)), ((size_t)aP->len * sizeof(*aP->charsP))) == 0 );
}

// Returns nonzero when layoutStringsMerge made the literal labeled labelP
// another's tail.
// That one's label is then in *rootPP, the chars before it there in
// *offsetP.
int
layoutStringTail(const char *labelP, const char **rootPP, int *offsetP)
{
StrEntry *eP;

    eP = entryLabeled(labelP);
    if( !eP || !eP->rootP )
    {
        return 0;
    }
    *rootPP = eP->rootP->labelP;
    *offsetP = eP->offset;
    return 1;
}

// Gives the literal labeled labelP separate words again, because the code
// names it in a form the rewrite does not know.
void
layoutStringOwn(const char *labelP)
{
StrEntry *eP;

    eP = entryLabeled(labelP);
    if( eP )
    {
        eP->rootP = NULL;
        eP->offset = 0;
    }
}

// Returns the words the tails save, with the tails' number in *tailsP.
int
layoutStringsSaved(int *tailsP)
{
StrEntry *eP;
int words;

    words = 0;
    *tailsP = 0;
    for( eP = gStringsP; eP; eP = eP->nextP )
    {
        if( eP->rootP )
        {
            words += ((eP->strP->len + 2) / 2);
            (*tailsP)++;
        }
    }
    return words;
}

// Rewrites textP's names of string literals that layoutStringsMerge made
// tails as their roots' addresses into outP.
// "Str<k>*2", with "+0n" or "-0n" after it or nothing, becomes
// "Str<r>*2+0m", m the sum of n and the chars before it in Str<r>.
// Returns 1 when something changed, 0 when nothing did, -1 when a tail is
// named in another form, its label in *badPP.
int
layoutTailText(const char *textP, char *outP, size_t size, const char **badPP)
{
char label[32];
const char *pP;
const char *rootP;
const char *startP;
size_t used;
long add;
long sign;
int offset;
int changed;
int len;

    used = 0;
    changed = 0;
    pP = textP;
    while( *pP )
    {
        startP = pP;
        if( (strncmp(pP, "Str", 3) == 0) && isdigit((unsigned char)pP[3])
            && ((pP == textP) || !(isalnum((unsigned char)pP[-1]) || (pP[-1] == '_'))) )
        {
            pP += 3;
            while( isdigit((unsigned char)*pP) )
            {
                pP++;
            }
            len = (int)(pP - startP);
            if( (len < (int)sizeof(label)) && !isalnum((unsigned char)*pP) && (*pP != '_') )
            {
                memcpy(label, startP, (size_t)len);
                label[len] = '\0';
                if( layoutStringTail(label, &rootP, &offset) )
                {
                    if( strncmp(pP, "*2", 2) != 0 )
                    {
                        *badPP = treeStrdup(label);
                        return -1;
                    }
                    pP += 2;
                    add = 0;
                    if( ((*pP == '+') || (*pP == '-')) && isdigit((unsigned char)pP[1]) )
                    {
                        // am1 reads a number as octal.
                        sign = ( (*pP == '-')?-1:1 );
                        pP++;
                        while( (*pP >= '0') && (*pP <= '7') )
                        {
                            add = (add * 8) + (*pP - '0');
                            pP++;
                        }
                        if( isdigit((unsigned char)*pP) || isalpha((unsigned char)*pP) || (*pP == '*') || (*pP == '/') )
                        {
                            *badPP = treeStrdup(label);
                            return -1;
                        }
                        add *= sign;
                    }
                    else if( (*pP == '*') || (*pP == '/') || isalnum((unsigned char)*pP) )
                    {
                        *badPP = treeStrdup(label);
                        return -1;
                    }
                    add += offset + gGenStrTailOffByOne;
                    if( add > 0 )
                    {
                        used += (size_t)snprintf(outP + used, (used < size)?(size - used):0, "%s*2+0%lo", rootP, (unsigned long)add);
                    }
                    else if( add < 0 )
                    {
                        used += (size_t)snprintf(outP + used, (used < size)?(size - used):0, "%s*2-0%lo", rootP, (unsigned long)-add);
                    }
                    else
                    {
                        used += (size_t)snprintf(outP + used, (used < size)?(size - used):0, "%s*2", rootP);
                    }
                    changed = 1;
                    continue;
                }
            }
            pP = startP + len;
            if( used + (size_t)len < size )
            {
                memcpy(outP + used, startP, (size_t)len);
            }
            used += (size_t)len;
            continue;
        }
        if( used + 1 < size )
        {
            outP[used] = *pP;
        }
        used++;
        pP++;
    }
    if( used >= size )
    {
        diagFatal("a string literal's address is too long to rewrite");
    }
    outP[used] = '\0';
    return changed;
}

// Gives every ASCII literal separate words again, undoing
// layoutStringsMerge.
void
layoutStringsUnmerge(void)
{
StrEntry *eP;

    for( eP = gStringsP; eP; eP = eP->nextP )
    {
        eP->rootP = NULL;
        eP->offset = 0;
        eP->tailsP = NULL;
        eP->lastTailP = NULL;
        eP->nextTailP = NULL;
    }
}

// Compares two ASCII literals' entries by their text read from its end,
// the shorter first where one ends the other, then by the list's order.
// The literals a text ends are then together, just after it and its equals.
static int
endOrder(const void *aP, const void *bP)
{
const StrEntry *xP;
const StrEntry *yP;
int i;
int cx;
int cy;

    xP = *(StrEntry * const *)aP;
    yP = *(StrEntry * const *)bP;
    for( i = 0; (i < xP->strP->len) && (i < yP->strP->len); i++ )
    {
        cx = xP->strP->charsP[xP->strP->len - 1 - i];
        cy = yP->strP->charsP[yP->strP->len - 1 - i];
        if( cx != cy )
        {
            return ( (cx < cy)?-1:1 );
        }
    }
    if( xP->strP->len != yP->strP->len )
    {
        return ( (xP->strP->len < yP->strP->len)?-1:1 );
    }
    return ( (xP->index < yP->index)?-1:((xP->index > yP->index)?1:0) );
}

// Returns, of two places in sortedPP, the one a literal ending both would
// take as its root, the longer or else the first in the list.
static int
rootBetter(StrEntry **sortedPP, int a, int b)
{
const StrEntry *xP;
const StrEntry *yP;

    xP = sortedPP[a];
    yP = sortedPP[b];
    if( xP->strP->len != yP->strP->len )
    {
        return ( (xP->strP->len > yP->strP->len)?a:b );
    }
    return ( (xP->index < yP->index)?a:b );
}

// Makes each ASCII literal whose text ends another's, the same text
// included, a tail of the longest such literal, the first in the list of
// equal ones.
// Returns the number made tails.
// Notes:
// - The root is no literal's tail, since a longer one ending it would also
//   end the first, and an earlier equal one would have been chosen.
// - A FIODEC or Type 340 block keeps its words, since it starts with its
//   shift.
// - The ASCII literals are sorted by their text read from its end, so
//   those a literal ends are the run starting at its first equal, found by
//   a binary search.
// - The run's root is read from a table of the best root in each run of
//   2^k places, so thousands of literals take no pairwise walk.
int
layoutStringsMerge(void)
{
StrEntry **sortedPP;
StrEntry *eP;
StrEntry *bestP;
int *posP;
int *tableP;
int levels;
int count;
int n;
int i;
int k;
int lo;
int hi;
int mid;
int pos;

    layoutStringsUnmerge();
    n = 0;
    for( eP = gStringsP; eP; eP = eP->nextP )
    {
        n += ( eP->packed?0:1 );
    }
    if( n == 0 )
    {
        return 0;
    }
    sortedPP = malloc((size_t)n * sizeof(StrEntry *));
    posP = malloc((size_t)gStrEntries * sizeof(int));
    levels = 1;
    while( (1 << levels) <= n )
    {
        levels++;
    }
    tableP = malloc((size_t)levels * (size_t)n * sizeof(int));
    if( !sortedPP || !posP || !tableP )
    {
        diagFatal("out of memory");
    }
    n = 0;
    for( eP = gStringsP; eP; eP = eP->nextP )
    {
        if( !eP->packed )
        {
            sortedPP[n++] = eP;
        }
    }
    qsort(sortedPP, (size_t)n, sizeof(StrEntry *), endOrder);
    for( i = 0; i < n; i++ )
    {
        posP[sortedPP[i]->index] = i;
        tableP[i] = i;
    }
    // tableP[k * n + i] is the best root among places i to i + 2^k - 1.
    for( k = 1; k < levels; k++ )
    {
        for( i = 0; (i + (1 << k)) <= n; i++ )
        {
            tableP[(k * n) + i] = rootBetter(sortedPP, tableP[((k - 1) * n) + i], tableP[((k - 1) * n) + i + (1 << (k - 1))]);
        }
    }
    count = 0;
    for( eP = gStringsP; eP; eP = eP->nextP )
    {
        if( eP->packed )
        {
            continue;
        }
        // The search finds the run of literals eP ends, its equals before
        // it and those after it that it ends, together in the order.
        pos = posP[eP->index];
        lo = 0;
        hi = pos;
        while( lo < hi )
        {
            mid = (lo + hi) / 2;
            if( textEnds(eP->strP, sortedPP[mid]->strP) )
            {
                hi = mid;
            }
            else
            {
                lo = mid + 1;
            }
        }
        i = lo;
        lo = pos;
        hi = n - 1;
        while( lo < hi )
        {
            mid = (lo + hi + 1) / 2;
            if( textEnds(eP->strP, sortedPP[mid]->strP) )
            {
                lo = mid;
            }
            else
            {
                hi = mid - 1;
            }
        }
        k = 0;
        while( (1 << (k + 1)) <= ((lo - i) + 1) )
        {
            k++;
        }
        bestP = sortedPP[rootBetter(sortedPP, tableP[(k * n) + i], tableP[(k * n) + lo - (1 << k) + 1])];
        if( bestP != eP )
        {
            eP->rootP = bestP;
            eP->offset = bestP->strP->len - eP->strP->len;
            if( bestP->lastTailP )
            {
                bestP->lastTailP->nextTailP = eP;
            }
            else
            {
                bestP->tailsP = eP;
            }
            bestP->lastTailP = eP;
            count++;
        }
    }
    free(sortedPP);
    free(posP);
    free(tableP);
    return count;
}

// Returns the element step of a pointer type, in chars for a byte address,
// in words for a word address.
static long
pointerScale(Type *pointerP)
{
int size;

    size = typeSize(pointerP->baseP);
    if( size <= 0 )
    {
        return 1;
    }
    if( typeIsByteAddressed(pointerP) )
    {
        return size;
    }
    return ( size / 2 );
}

// Returns the label of a variable named in an address constant, fnP's name
// for it in code, else the name its data has.
// A variable with linkage is named as file fileIndex, the code's file,
// names it, since a callee inlined in fnP may be another file's.
static const char *
labelOf(FuncInfo *fnP, int fileIndex, Symbol *symP)
{
    if( fnP && progIsStatic(symP) )
    {
        if( !symP->asmNameP )
        {
            symP->asmNameP = progSymLabel(symP, fileIndex);
        }
        return symP->asmNameP;
    }
    if( fnP )
    {
        return layoutName(fnP, symP);
    }
    if( progIsStatic(symP) )
    {
        return progSymLabel(symP, fileIndex);
    }
    return symP->asmNameP;
}

// Writes the address of the object lvalue nP names as am1 text, its word
// address, or its byte address when byte is set.
// Returns 1 when it is a constant, 0 when it is not.
static int
objectAddress(FuncInfo *fnP, int fileIndex, Node *nP, int byte, char *textP, size_t size)
{
const char *labelP;
Type *typeP;
char inner[256];
int offset;

    switch( nP->kind )
    {
    case N_IDENT:
        if( (nP->symP->kind != SYM_VAR) || !(labelP = labelOf(fnP, fileIndex, nP->symP)) )
        {
            return 0;
        }
        typeP = typeUnqualified(nP->symP->typeP);
        if( !byte )
        {
            snprintf(textP, size, "%s", labelP);
        }
        else if( typeIsByte(typeP) )
        {
            // A char or _Bool alone in its word holds its value in the low
            // half.
            snprintf(textP, size, "%s*2+1", labelP);
        }
        else
        {
            snprintf(textP, size, "%s*2", labelP);
        }
        return 1;
    case N_STRING:
        if( !byte )
        {
            return 0;
        }
        layoutStringAddr(nP->strP, textP, size);
        return 1;
    case N_DEREF:
        return layoutAddrConst(fnP, fileIndex, nP->aP, textP, size);
    case N_COMPLIT:
        // A file-scope literal is its static object, named by the
        // identifier the checker made.
        // One in a function is not a constant.
        if( !nP->op )
        {
            return 0;
        }
        return objectAddress(fnP, fileIndex, nP->bP, byte, textP, size);
    case N_MEMBER:
        // A struct starts on a word, so its word address and the member's
        // offset in chars make either address.
        if( !objectAddress(fnP, fileIndex, nP->aP, 0, inner, sizeof(inner)) )
        {
            return 0;
        }
        offset = nP->memberP->offset;
        if( byte )
        {
            snprintf(textP, size, "(%s)*2+0%o", inner, offset);
        }
        else if( (offset % 2) != 0 )
        {
            return 0;
        }
        else if( offset == 0 )
        {
            snprintf(textP, size, "%s", inner);
        }
        else
        {
            snprintf(textP, size, "%s+0%o", inner, (offset / 2));
        }
        return 1;
    default:
        return 0;
    }
}

// Writes the address of the object lvalue nP names as am1 text, its word
// address, or its byte address when byte is set.
// Returns 1 when it is a constant, 0 when it is not.
int
layoutObjectAddr(FuncInfo *fnP, int fileIndex, Node *nP, int byte, char *textP, size_t size)
{
    return objectAddress(fnP, fileIndex, nP, byte, textP, size);
}

// Writes the address of function designator nP as am1 text, the label of
// its pointer entry, or the value of the pointer *p names when constant.
// Returns 1 when it is either, 0 when it is neither.
static int
functionAddress(FuncInfo *fnP, int fileIndex, Node *nP, char *textP, size_t size)
{
const char *labelP;

    if( (nP->kind == N_IDENT) && (nP->symP->kind == SYM_FUNC) )
    {
        if( !(labelP = progEntryOf(nP->symP, fileIndex)) )
        {
            return 0;
        }
        snprintf(textP, size, "%s", labelP);
        return 1;
    }
    if( nP->kind == N_DEREF )
    {
        return layoutAddrConst(fnP, fileIndex, nP->aP, textP, size);
    }
    return 0;
}

// Returns a pointer constant's word under a conversion between pointer
// types, as the code's sal 1s or sar 1s leaves it.
// A byte address is twice the word address.
TaBits
layoutPtrConvBits(ConvKind kind, TaBits bits)
{
    if( kind == CV_BYTE2WORD )
    {
        return taShift(TA_SHR, TA_S18, bits, 1);
    }
    if( kind == CV_WORD2BYTE )
    {
        return taShift(TA_SHL, TA_S18, bits, 1);
    }
    return bits;
}

// Works out a pointer expression made of constants alone, as its code
// would, in *bitsP.
// am1's own arithmetic on the text is not the machine's once a word's top
// bit is set.
// Returns 1 when nP is one, 0 when it is not.
static int
pointerBits(Node *nP, TaBits *bitsP)
{
TaBits step;
TaStatus status;
long long offset;

    if( nP->kind == N_CONST )
    {
        *bitsP = taNormalize(typeTaKind(nP->typeP), nP->bits);
        return 1;
    }
    if( !typeIsPointer(nP->typeP) )
    {
        return 0;
    }
    if( (nP->kind == N_CONV) || (nP->kind == N_CAST) )
    {
        if( ((nP->op != CV_NONE) && (nP->op != CV_PTR) && (nP->op != CV_WORD2BYTE) && (nP->op != CV_BYTE2WORD)) || !pointerBits(nP->aP, bitsP) )
        {
            return 0;
        }
        *bitsP = layoutPtrConvBits(nP->op, *bitsP);
        return 1;
    }
    if( ((nP->kind != N_ADD) && (nP->kind != N_SUB)) || (nP->bP->kind != N_CONST) || !pointerBits(nP->aP, bitsP) )
    {
        return 0;
    }
    offset = taToValue(typeTaKind(nP->bP->typeP), nP->bP->bits) * pointerScale(nP->typeP);
    if( offset != 0 )
    {
        step = (TaBits)((offset < 0)?~(-offset):offset);
        *bitsP = taBinary((nP->kind == N_ADD)?TA_ADD:TA_SUB, TA_S18, *bitsP, step, &status);
    }
    return 1;
}

// Writes the address constant pointer expression nP is as am1 text, for the
// code of fnP, or for a data initializer of file fileIndex when fnP is NULL.
// Returns 1 when it is one, 0 when it is not.
int
layoutAddrConst(FuncInfo *fnP, int fileIndex, Node *nP, char *textP, size_t size)
{
char inner[256];
long long offset;
TaBits bits;

    if( pointerBits(nP, &bits) )
    {
        snprintf(textP, size, "0%llo", (bits & 0777777));
        return 1;
    }
    switch( nP->kind )
    {
    case N_FIODEC:
        snprintf(textP, size, "%s", layoutFiodec(nP->strP));
        return 1;
    case N_TYPE340:
        snprintf(textP, size, "%s", layoutType340(nP->strP));
        return 1;
    case N_ADDR:
        if( nP->aP->typeP->kind == TY_FUNCTION )
        {
            return functionAddress(fnP, fileIndex, nP->aP, textP, size);
        }
        return objectAddress(fnP, fileIndex, nP->aP, typeIsByteAddressed(nP->typeP), textP, size);
    case N_CONV:
    case N_CAST:
        switch( nP->op )
        {
        case CV_FUNC2PTR:
            return functionAddress(fnP, fileIndex, nP->aP, textP, size);
        case CV_NONE:
        case CV_PTR:
            return layoutAddrConst(fnP, fileIndex, nP->aP, textP, size);
        case CV_DECAY:
            return objectAddress(fnP, fileIndex, nP->aP, typeIsByteAddressed(nP->typeP), textP, size);
        case CV_WORD2BYTE:
            if( !layoutAddrConst(fnP, fileIndex, nP->aP, inner, sizeof(inner)) )
            {
                return 0;
            }
            snprintf(textP, size, "(%s)*2", inner);
            return 1;
        case CV_BYTE2WORD:
            if( !layoutAddrConst(fnP, fileIndex, nP->aP, inner, sizeof(inner)) )
            {
                return 0;
            }
            snprintf(textP, size, "(%s)/2", inner);
            return 1;
        default:
            return 0;
        }
    case N_ADD:
    case N_SUB:
        if( !typeIsPointer(nP->typeP) || (nP->bP->kind != N_CONST) || !layoutAddrConst(fnP, fileIndex, nP->aP, inner, sizeof(inner)) )
        {
            return 0;
        }
        offset = taToValue(typeTaKind(nP->bP->typeP), nP->bP->bits) * pointerScale(nP->typeP);
        if( nP->kind == N_SUB )
        {
            offset = -offset;
        }
        if( offset == 0 )
        {
            snprintf(textP, size, "%s", inner);
        }
        else
        {
            snprintf(textP, size, "%s%c0%llo", inner, (offset < 0)?'-':'+', (offset < 0)?-offset:offset);
        }
        return 1;
    default:
        return 0;
    }
}

// Gives a static local its data object, initP its checked initializer or
// NULL, fileIndex its file.
// Returns the data record.
DataInfo *
layoutStaticLocal(Symbol *symP, Node *initP, int fileIndex)
{
DataInfo *dP;
char *labelP;
size_t size;

    gStaticCount++;
    dP = treeAlloc(sizeof(DataInfo));
    dP->nameP = symP->nameP;
    // The label is S<k> and the C name.
    // k first keeps every label unique.
    size = strlen(symP->nameP) + 32;
    labelP = treeAlloc(size);
    snprintf(labelP, size, "S%d_%s", gStaticCount, symP->nameP);
    dP->labelP = labelP;
    dP->symP = symP;
    dP->initP = initP;
    dP->fileIndex = fileIndex;
    dP->reachable = 1;
    symP->asmNameP = dP->labelP;
    if( gStaticTailP )
    {
        gStaticTailP->nextP = dP;
    }
    else
    {
        gStaticsP = dP;
    }
    gStaticTailP = dP;
    return dP;
}

// Writes a block of words under a label, as one word of 0 or a table.
static void
writeBlock(FILE *outP, const char *labelP, int words, const char *commentP)
{
    if( words <= 1 )
    {
        fprintf(outP, "%s, 0%*s// %s\n", labelP, 12, "", commentP);
    }
    else
    {
        fprintf(outP, "%s,%*s// %s, %d words\n", labelP, 14, "", commentP, words);
        // am1 reads numbers in octal.
        fprintf(outP, "    table 0%o\n", words);
    }
}

// Writes size slots, as frames.c shares them, each label on the line of
// its first slot.
// The labels starting on one slot go on separate lines, the last one
// holding the word, or a table up to the next slot a label starts on.
void
layoutWriteSlots(FILE *outP, const FrameSlot *slotsP, int count, int size, const char *movedP)
{
const FrameSlot *sP;
const FrameSlot *aP;
const FrameSlot *bP;
int *orderP;
int named;
int next;
int last;
int run;
int i;
int j;
int k;

    orderP = malloc((size_t)(count + 1) * sizeof(int));
    if( !orderP )
    {
        diagFatal("out of memory");
    }
    // The labels go in order by slot, a width-0 label first, then in the
    // order given.
    // A label of width 0, F<n>z, only marks its slot, which may be the one
    // after the last, so coming first it never holds the word.
    for( i = 0; i < count; i++ )
    {
        for( j = i; j > 0; j-- )
        {
            aP = &slotsP[orderP[j - 1]];
            bP = &slotsP[i];
            if( (aP->slot < bP->slot) || ((aP->slot == bP->slot) && ((aP->width == 0) || (bP->width > 0))) )
            {
                break;
            }
            orderP[j] = orderP[j - 1];
        }
        orderP[j] = i;
    }
    for( i = 0; i < count; i = k )
    {
        for( k = i + 1; (k < count) && (slotsP[orderP[k]].slot == slotsP[orderP[i]].slot); k++ )
        {
        }
        next = ( (k < count)?slotsP[orderP[k]].slot:size );
        run = next - slotsP[orderP[i]].slot;
        // A slot movedP marks is a jda entry's word, written there.
        // movedP is NULL when none is.
        // framesTakeWord moves only a slot of one-word labels alone, so no
        // block or run loses a word.
        if( movedP && (slotsP[orderP[i]].slot < size) && movedP[slotsP[orderP[i]].slot] )
        {
            continue;
        }
        // A label split off its slot by FrameSlot's split, a jda entry's
        // separate word, is not written.
        // The slot's word goes on the last label left, or alone.
        for( last = k - 1; (last >= i) && slotsP[orderP[last]].split; last-- )
        {
        }
        if( last < i )
        {
            if( run == 1 )
            {
                fprintf(outP, "    0\n");
            }
            else if( run > 1 )
            {
                fprintf(outP, "    table 0%o\n", run);
            }
            continue;
        }
        for( j = i; j <= last; j++ )
        {
            sP = &slotsP[orderP[j]];
            if( sP->split )
            {
                continue;
            }
            named = ( sP->commentP && sP->commentP[0] );
            if( (run == 0) || ((sP->width == 0) && (j < last)) )
            {
                // Past the last slot, or before the label holding the word,
                // the label only marks what follows.
                fprintf(outP, "%s,\n", sP->labelP);
                continue;
            }
            if( sP->width == 0 )
            {
                // No word starts on its slot, which is inside another
                // block, so the rest of that block follows it as a table.
                fprintf(outP, "%s,\n    table 0%o\n", sP->labelP, run);
                continue;
            }
            if( (j < last) || (run > 1) )
            {
                fprintf(outP, "%s,", sP->labelP);
            }
            else
            {
                fprintf(outP, "%s, 0", sP->labelP);
            }
            if( (j == last) && (run > 1) )
            {
                // am1 reads numbers in octal.
                fprintf(outP, "%*s// %s%s%d slots\n    table 0%o\n", 14, "", named?sP->commentP:"", named?", ":"", run, run);
            }
            else if( named )
            {
                fprintf(outP, "%*s// %s\n", 12, "", sP->commentP);
            }
            else
            {
                fprintf(outP, "\n");
            }
        }
    }
    free(orderP);
}

// Writes fnP's frame a word each.
// The return word comes first, then F<n>p0 for a struct result's address,
// the parameters, the variable arguments' address, automatics, temporaries.
static void
writeWords(FILE *outP, FuncInfo *fnP)
{
Param *pP;
int i;

    fprintf(outP, "F%dr, 0\n", fnP->number);
    if( typeIsStructOrUnion(fnP->defP->typeP->baseP) )
    {
        fprintf(outP, "F%dp0, 0%*s// the result's address\n", fnP->number, 12, "");
    }
    pP = fnP->defP->typeP->paramsP;
    for( i = 1; i <= fnP->paramCount; i++ )
    {
        if( (i == 1) && fnP->jdaWordMoved )
        {
            // The jda entry's word holds the first parameter.
            pP = pP?pP->nextP:NULL;
            continue;
        }
        writeBlock(outP, layoutParamWord(fnP, i), pP?layoutWords(pP->typeP):1, (pP && pP->nameP)?pP->nameP:"");
        pP = pP?pP->nextP:NULL;
    }
    if( fnP->defP->typeP->isVariadic )
    {
        fprintf(outP, "F%dp%d, 0%*s// the variable arguments' address\n", fnP->number, (fnP->paramCount + 1), 12, "");
    }
    for( i = 1; i <= fnP->localCount; i++ )
    {
        writeBlock(outP, layoutLocalWord(fnP, i), fnP->localWordsP[i - 1], fnP->localNamesPP[i - 1]);
    }
    for( i = 1; i <= fnP->tempCount; i++ )
    {
        fprintf(outP, "F%dt%d, 0\n", fnP->number, i);
    }
}

// Writes the pointer entry's words of a recursive function whose address is
// taken, which no save covers.
// They hold its return address and a struct result's address and copy.
void
layoutWriteEntryWords(FILE *outP, FuncInfo *fnP)
{
char label[48];

    if( !fnP->recursive || !fnP->addrTaken )
    {
        return;
    }
    fprintf(outP, "F%dq, 0%*s// the pointer entry's return\n", fnP->number, 12, "");
    if( typeIsStructOrUnion(fnP->defP->typeP->baseP) )
    {
        fprintf(outP, "F%db, 0%*s// the result's address\n", fnP->number, 12, "");
        snprintf(label, sizeof(label), "F%ds", fnP->number);
        writeBlock(outP, label, layoutWords(fnP->defP->typeP->baseP), "the result, kept");
    }
}

// Writes fnP's frame, its slots when frames.c shares them, else a word each,
// then for a recursive function F<n>z and the pointer entry's words.
// -size counts the frame in bss.
void
layoutWriteFrame(FILE *outP, FuncInfo *fnP)
{
    sizeMark(outP, SIZE_BSS);
    // A function a signal handler can reach has F<n>f before it all and
    // F<n>e after, the run a handler's call pushes.
    if( fnP->sigSet )
    {
        fprintf(outP, "F%df,\n", fnP->number);
    }
    if( fnP->frameSlots > 0 )
    {
        layoutWriteSlots(outP, fnP->slotsP, fnP->slotCount, fnP->frameSlots, fnP->slotMovedP);
    }
    else
    {
        writeWords(outP, fnP);
    }
    // A call in its cycle saves the frame from F<n>r up to F<n>z.
    // F<n>z follows a frame written a word each.
    // Among slots, frames.c puts it after the saved run.
    if( fnP->recursive )
    {
        if( fnP->frameSlots == 0 )
        {
            fprintf(outP, "F%dz,\n", fnP->number);
        }
        layoutWriteEntryWords(outP, fnP);
    }
    if( fnP->sigSet )
    {
        fprintf(outP, "F%de,\n", fnP->number);
    }
    sizeMark(outP, SIZE_TEXT);
}

// Writes characters as words, two to a word with the first in the high
// half, padded with zeros to total characters.
static void
writePacked(FILE *outP, const unsigned short *charsP, int count, int total)
{
unsigned int hi;
unsigned int lo;
int i;

    for( i = 0; i < total; i += 2 )
    {
        hi = (i < count)?(charsP[i] & 0777):0;
        lo = ((i + 1) < count)?(charsP[i + 1] & 0777):0;
        fprintf(outP, "    0%06o\n", ((hi << 9) | lo));
    }
}

// Writes a string as an am1 comment, its printable ASCII as it is and a dot
// for the rest.
static void
writeStringComment(FILE *outP, StrLit *strP)
{
    fprintf(outP, "// ");
    writeStringText(outP, strP);
    fprintf(outP, "\n");
}

// Writes a string's text in quotes, as writeStringComment renders it.
static void
writeStringText(FILE *outP, StrLit *strP)
{
int i;
int c;

    fprintf(outP, "\"");
    for( i = 0; (i < strP->len) && (i < 60); i++ )
    {
        c = strP->charsP[i];
        fputc(((c >= 040) && (c < 0177))?c:'.', outP);
    }
    fprintf(outP, "%s\"", (strP->len > 60)?"...":"");
}

// Returns the initializer with conversions that change no bits removed.
static Node *
initValue(Node *nP)
{
    while( nP && ((nP->kind == N_CONV) || (nP->kind == N_CAST)) && ((nP->op == CV_INT) || (nP->op == CV_NONE)) && (nP->aP->kind == N_CONST) )
    {
        nP = nP->aP;
    }
    return nP;
}

// Adds one item to an initializer's list.
static void
addItem(InitItems *itemsP, int offset, Type *typeP, Node *valueP, TaBits bits)
{
InitItem *iP;

    if( itemsP->count >= itemsP->cap )
    {
        itemsP->cap = (itemsP->cap * 2) + 16;
        itemsP->itemsP = realloc(itemsP->itemsP, (itemsP->cap * sizeof(InitItem)));
        if( !itemsP->itemsP )
        {
            diagFatal("out of memory");
        }
    }
    iP = &itemsP->itemsP[itemsP->count];
    iP->offset = offset;
    iP->typeP = typeP;
    iP->valueP = valueP;
    iP->bits = bits;
    iP->fieldP = NULL;
    itemsP->count++;
}

// Flattens the checked initializer of an object of typeP, at offset chars,
// into its scalars.
// What no item covers, a gap's subobject included, is zero.
void
layoutInitItems(InitItems *itemsP, Type *typeP, Node *initP, int offset)
{
Type *tP;
Node *eP;
Member *mP;
int size;
int len;
int i;

    if( !initP )
    {
        return;
    }
    if( (initP->kind == N_INITLIST) && (initP->op == INIT_GAP) )
    {
        // A subobject a designator skipped stays zero.
        return;
    }
    tP = typeUnqualified(typeP);
    // A string's chars go to the array's chars, with its zero where there
    // is room.
    if( (tP->kind == TY_ARRAY) && (initP->kind == N_STRING) )
    {
        len = initP->strP->len + 1;
        if( (tP->arrayLen >= 0) && (len > tP->arrayLen) )
        {
            len = (int)tP->arrayLen;
        }
        for( i = 0; i < len; i++ )
        {
            addItem(itemsP, (offset + i), tP->baseP, NULL, (i < initP->strP->len)?(initP->strP->charsP[i] & 0777):0);
        }
        return;
    }
    if( (tP->kind == TY_ARRAY) && (initP->kind == N_INITLIST) )
    {
        size = typeSize(tP->baseP);
        i = 0;
        for( eP = initP->aP; eP; eP = eP->nextP )
        {
            layoutInitItems(itemsP, tP->baseP, eP, (offset + (i * size)));
            i++;
        }
        return;
    }
    if( typeIsStructOrUnion(tP) && (initP->kind == N_INITLIST) )
    {
        // A union's list names the member it initializes.
        // An unnamed bit-field has no element and stays 0.
        mP = initP->memberP?initP->memberP:typeNamedMember(tP->tagP->membersP);
        for( eP = initP->aP; eP && mP; eP = eP->nextP )
        {
            if( typeIsPartField(mP) )
            {
                // A field's element is one scalar.
                // A gap leaves it 0.
                if( !((eP->kind == N_INITLIST) && (eP->op == INIT_GAP)) )
                {
                    addItem(itemsP, (offset + mP->offset), mP->typeP, eP, 0);
                    itemsP->itemsP[itemsP->count - 1].fieldP = mP;
                }
            }
            else
            {
                layoutInitItems(itemsP, mP->typeP, eP, (offset + mP->offset));
            }
            mP = typeNamedMember(mP->nextP);
        }
        return;
    }
    // Anything else is one item, a struct value included.
    addItem(itemsP, offset, tP, initP, 0);
}

// Puts one initializer item into a data object's words, its am1 text in
// textsPP for an address constant, its number in bitsP otherwise.
// Returns 1 when it is put, 0 when the item is not one c1 can write.
static int
imagePut(DataInfo *dP, InitItem *iP, TaBits *bitsP, const char **textsPP)
{
Node *nP;
char text[256];
TaBits bits;
unsigned long floatWords[3];
int word;
int count;
int k;
char *copyP;

    word = (iP->offset / 2);
    nP = iP->valueP?initValue(iP->valueP):NULL;
    if( iP->fieldP )
    {
        // A bit-field's low bits, as its type holds the constant, go in
        // among the word's other fields.
        if( !nP || (nP->kind != N_CONST) || !typeIsInteger(nP->typeP) )
        {
            return 0;
        }
        bits = taConvert(typeTaKind(nP->typeP), nP->bits, typeTaKind(iP->typeP));
        bitsP[word] |= ((bits << typeFieldShift(iP->fieldP)) & typeFieldMask(iP->fieldP));
        return 1;
    }
    if( typeSize(iP->typeP) == 1 )
    {
        if( nP && (nP->kind != N_CONST) )
        {
            return 0;
        }
        bits = nP?(nP->bits & 0777):iP->bits;
        // The first char of a word is its high half.
        bitsP[word] |= ((iP->offset % 2) == 0)?(bits << 9):bits;
        return 1;
    }
    if( !nP || ((iP->offset % 2) != 0) || !layoutSupported(iP->typeP) || typeIsStructOrUnion(iP->typeP) || (iP->typeP->kind == TY_ARRAY) )
    {
        return 0;
    }
    if( typeIsPointer(iP->typeP) && layoutAddrConst(NULL, dP->fileIndex, nP, text, sizeof(text)) )
    {
        copyP = treeStrdup(text);
        textsPP[word] = copyP;
        return 1;
    }
    if( typeIsInteger(iP->typeP) && (nP->kind == N_CONST) && (typeSize(iP->typeP) == 4) )
    {
        // A long's two words go high first.
        // A constant of another type is converted as the conversion
        // initValue removed would convert it.
        bits = taConvert(typeTaKind(nP->typeP), nP->bits, typeTaKind(iP->typeP));
        bitsP[word] = ((bits >> 18) & 0777777);
        bitsP[word + 1] = (bits & 0777777);
        return 1;
    }
    if( typeIsInteger(iP->typeP) && (nP->kind == N_CONST) )
    {
        // The bits go as they are, so a -0 stays -0.
        bitsP[word] = (nP->bits & 0777777);
        return 1;
    }
    if( typeIsFloating(typeUnqualified(iP->typeP)) && (nP->kind == N_CONST) && typeIsFloating(typeUnqualified(nP->typeP)) )
    {
        // A double has three words, a float two.
        // The constant is already rounded to the object's type.
        count = taFloatWords(nP->bits, typeTaKind(typeUnqualified(iP->typeP)), floatWords);
        for( k = 0; k < count; k++ )
        {
            bitsP[word + k] = floatWords[k];
        }
        return 1;
    }
    return 0;
}

// Makes the am1 text of each word of an initialized data object, once, and
// keeps it on the object.
// Returns 1 when the text is made, or 0, reporting an error, when c1
// cannot write the object's initializer.
static int
dataWords(DataInfo *dP)
{
InitItems items;
TaBits *bitsP;
const char **textsPP;
char text[32];
int words;
int i;

    if( dP->wordsPP )
    {
        return 1;
    }
    words = layoutWords(dP->symP->typeP);
    bitsP = treeAlloc(words * sizeof(TaBits));
    textsPP = treeAlloc(words * sizeof(const char *));
    memset(bitsP, 0, (words * sizeof(TaBits)));
    memset(textsPP, 0, (words * sizeof(const char *)));
    items.itemsP = NULL;
    items.count = 0;
    items.cap = 0;
    if( (typeUnqualified(dP->symP->typeP)->kind == TY_ARRAY) || typeIsStructOrUnion(dP->symP->typeP) )
    {
        layoutInitItems(&items, dP->symP->typeP, dP->initP, 0);
    }
    else
    {
        // The value of a scalar alone in its word, a char or _Bool
        // included, fills the word, so a char's is its low half.
        addItem(&items, 0, typeIsByte(dP->symP->typeP)?typeBasic(TY_INT):typeUnqualified(dP->symP->typeP), dP->initP, 0);
    }
    for( i = 0; i < items.count; i++ )
    {
        if( !imagePut(dP, &items.itemsP[i], bitsP, textsPP) )
        {
            // When quiet, the write of the data reports the error.
            if( !gDataQuiet )
            {
                diagError(dP->symP->loc, "initializer of '%s' is not supported", dP->nameP);
            }
            free(items.itemsP);
            return 0;
        }
    }
    free(items.itemsP);
    for( i = 0; i < words; i++ )
    {
        if( !textsPP[i] )
        {
            snprintf(text, sizeof(text), "0%06llo", (bitsP[i] & 0777777));
            textsPP[i] = treeStrdup(text);
        }
    }
    dP->wordsPP = textsPP;
    dP->wordCount = words;
    return 1;
}

// Makes the words of every initialized data object the program writes, so
// the string literals they name are in the list before layoutStringsMerge.
// They are made in layoutWriteData's order, so the literals get the same
// labels, and an initializer that cannot be written is reported there.
void
layoutStringsEnterData(void)
{
DataInfo *listsPP[2];
DataInfo *dP;
int k;

    listsPP[0] = gProgram.dataP;
    listsPP[1] = gStaticsP;
    gDataQuiet = 1;
    for( k = 0; k < 2; k++ )
    {
        for( dP = listsPP[k]; dP; dP = dP->nextP )
        {
            if( dP->reachable && !dP->runtimeFileP && dP->initP && layoutSupported(dP->symP->typeP) )
            {
                dataWords(dP);
            }
        }
    }
    gDataQuiet = 0;
}

// Treats the data words made so far as gen.c's string tails treat the code.
// With rewrite clear, a tail a word names in a form layoutTailText does not
// know gets separate words again.
// With rewrite set, each word naming a tail names its root's address
// instead.
void
layoutStringsTailData(int rewrite)
{
char text[512];
DataInfo *listsPP[2];
DataInfo *dP;
const char *badP;
int r;
int k;
int i;

    listsPP[0] = gProgram.dataP;
    listsPP[1] = gStaticsP;
    for( k = 0; k < 2; k++ )
    {
        for( dP = listsPP[k]; dP; dP = dP->nextP )
        {
            for( i = 0; dP->wordsPP && (i < dP->wordCount); i++ )
            {
                r = layoutTailText(dP->wordsPP[i], text, sizeof(text), &badP);
                if( !rewrite && (r < 0) )
                {
                    layoutStringOwn(badP);
                }
                else if( rewrite && (r > 0) )
                {
                    dP->wordsPP[i] = treeStrdup(text);
                }
            }
        }
    }
}

// Writes one initialized data object under its label, or unlabeled for the
// copy -restartable restores it from.
static void
writeInitialized(FILE *outP, DataInfo *dP, int labeled)
{
Node *nP;
int i;

    if( !dataWords(dP) )
    {
        return;
    }
    if( labeled )
    {
        fprintf(outP, "%s,%*s// %s, %d word%s\n", dP->labelP, 14, "", dP->nameP, dP->wordCount, (dP->wordCount == 1)?"":"s");
        nP = initValue(dP->initP);
        if( nP && (nP->kind == N_STRING) )
        {
            writeStringComment(outP, nP->strP);
        }
    }
    for( i = 0; i < dP->wordCount; i++ )
    {
        fprintf(outP, "    %s\n", bankHomeWord(dP->wordsPP[i]));
    }
}

// Writes one pass over a list of data records, the initialized ones when
// initialized is set, else the rest.
// With copy set, the initialized ones are written unlabeled.
static void
writeDataList(FILE *outP, DataInfo *dP, int initialized, int copy)
{
    for( ; dP; dP = dP->nextP )
    {
        if( !dP->reachable || dP->runtimeFileP || ((dP->initP != NULL) != initialized) )
        {
            continue;
        }
        if( !layoutSupported(dP->symP->typeP) )
        {
            if( !copy )
            {
                diagError(dP->symP->loc, "type '%s' of '%s' is not supported", typeName(dP->symP->typeP), dP->nameP);
            }
            continue;
        }
        if( initialized )
        {
            writeInitialized(outP, dP, !copy);
        }
        else
        {
            writeBlock(outP, dP->labelP, layoutWords(dP->symP->typeP), dP->nameP);
        }
    }
}

// Writes every data object the program reaches.
// The initialized words lie between __idata and __eidata.
// With restartable set, a copy of them follows at __icopy, from which the
// start-up code restores them.
// -size counts the initialized words and the copy in data, the rest in bss.
void
layoutWriteData(FILE *outP, int restartable)
{
    sizeMark(outP, SIZE_DATA);
    fprintf(outP, "// initialized data: its values come from the tape\n");
    fprintf(outP, "__idata,\n");
    writeDataList(outP, gProgram.dataP, 1, 0);
    writeDataList(outP, gStaticsP, 1, 0);
    fprintf(outP, "__eidata,\n");
    if( restartable )
    {
        fprintf(outP, "// -restartable: the initialized data's first values, copied back at start\n");
        fprintf(outP, "__icopy,\n");
        writeDataList(outP, gProgram.dataP, 1, 1);
        writeDataList(outP, gStaticsP, 1, 1);
    }
    sizeMark(outP, SIZE_BSS);
    fprintf(outP, "// uninitialized data: the start-up code zeroes __bss to __ebss\n");
    fprintf(outP, "__bss,\n");
    writeDataList(outP, gProgram.dataP, 0, 0);
    writeDataList(outP, gStaticsP, 0, 0);
    fprintf(outP, "__ebss,\n");
    sizeMark(outP, SIZE_TEXT);
}

// Writes every string literal used, an ASCII one zero-ended and packed as
// am1's ascii directive packs it, a __fiodec one as fiodec.c packs it, a
// __type340 one as t340lit.c packs it.
// It runs after the data is written, whose initializers may name strings.
void
layoutWriteStrings(FILE *outP)
{
StrEntry *eP;

    if( gStringsP )
    {
        fprintf(outP, "// string literals\n");
    }
    sizeMark(outP, SIZE_DATA);
    for( eP = gStringsP; eP; eP = eP->nextP )
    {
        writeStringEntry(outP, eP);
    }
    sizeMark(outP, SIZE_TEXT);
}

// Writes one literal's label, its text as a comment, each literal that is
// its tail named in a comment, and its words.
// A tail writes nothing, since the code names it by its root's address.
static void
writeStringEntry(FILE *outP, StrEntry *eP)
{
unsigned int *wordsP;
StrEntry *tP;
int words;
int i;

    if( eP->rootP )
    {
        return;
    }
    fprintf(outP, "%s,\n", eP->labelP);
    writeStringComment(outP, eP->strP);
    for( tP = eP->tailsP; tP; tP = tP->nextTailP )
    {
        if( tP->rootP == eP )
        {
            if( tP->offset > 0 )
            {
                fprintf(outP, "// and %s, %s*2+0%o: ", tP->labelP, eP->labelP, tP->offset);
            }
            else
            {
                fprintf(outP, "// and %s, %s*2: ", tP->labelP, eP->labelP);
            }
            writeStringText(outP, tP->strP);
            fprintf(outP, "\n");
        }
    }
    if( eP->packed == STR_ASCII )
    {
        writePacked(outP, eP->strP->charsP, eP->strP->len, (((eP->strP->len + 2) / 2) * 2));
        return;
    }
    words = stringWords(eP);
    wordsP = malloc(words * sizeof(*wordsP));
    if( !wordsP )
    {
        diagFatal("out of memory");
    }
    if( eP->packed == STR_TYPE340 )
    {
        t340Pack(eP->strP->charsP, eP->strP->len, wordsP, NULL);
    }
    else
    {
        fiodecPack(eP->strP->charsP, eP->strP->len, wordsP);
    }
    for( i = 0; i < words; i++ )
    {
        fprintf(outP, "    0%06o\n", (wordsP[i] & 0777777));
    }
    free(wordsP);
}

// Returns the words a literal takes, for an ASCII one its characters, zero
// and padding, for a FIODEC block its codes and end word, for a Type 340
// block its codes, and 0 for a tail.
static int
stringWords(StrEntry *eP)
{
    if( eP->rootP )
    {
        return 0;
    }
    if( eP->packed == STR_FIODEC )
    {
        return fiodecPack(eP->strP->charsP, eP->strP->len, NULL);
    }
    if( eP->packed == STR_TYPE340 )
    {
        return t340Pack(eP->strP->charsP, eP->strP->len, NULL, NULL);
    }
    return ((eP->strP->len + 2) / 2);
}

// The calls below serve banks.c's placement over several banks.

// Returns the static locals, kept apart from the program's other data.
DataInfo *
layoutStatics(void)
{
    return gStaticsP;
}

// Returns nonzero when a data object is one the program's image holds,
// reached and not the run-time's.
// An unsupported type or an initializer c1 cannot write is reported.
int
layoutDataReady(DataInfo *dP)
{
    if( !dP->reachable || dP->runtimeFileP )
    {
        return 0;
    }
    if( !layoutSupported(dP->symP->typeP) )
    {
        diagError(dP->symP->loc, "type '%s' of '%s' is not supported", typeName(dP->symP->typeP), dP->nameP);
        return 0;
    }
    if( dP->initP && !dataWords(dP) )
    {
        return 0;
    }
    return 1;
}

// Returns the am1 text of initialized word i of dP, made by
// layoutDataReady.
const char *
layoutDataWord(DataInfo *dP, int i)
{
    return dP->wordsPP[i];
}

// Returns the number of string literals the program uses.
int
layoutStringCount(void)
{
    return gStrEntries;
}

// Gives string literal index's label in *labelPP and its words, zero and
// padding included, in *wordsP.
void
layoutStringInfo(int index, const char **labelPP, int *wordsP)
{
StrEntry *eP;

    eP = gStrByIndexPP[index];
    *labelPP = eP->labelP;
    *wordsP = stringWords(eP);
}

// Writes string literal index, as layoutWriteStrings writes each, in data
// for -size.
void
layoutWriteString(FILE *outP, int index)
{
    sizeMark(outP, SIZE_DATA);
    writeStringEntry(outP, gStrByIndexPP[index]);
    sizeMark(outP, SIZE_TEXT);
}

// Writes a data object's label, with its name and size as a comment.
void
layoutWriteDataLabel(FILE *outP, DataInfo *dP)
{
Node *nP;
int words;

    words = layoutWords(dP->symP->typeP);
    fprintf(outP, "%s,%*s// %s, %d word%s\n", dP->labelP, 14, "", dP->nameP, words, (words == 1)?"":"s");
    nP = dP->initP?initValue(dP->initP):NULL;
    if( nP && (nP->kind == N_STRING) )
    {
        writeStringComment(outP, nP->strP);
    }
}
