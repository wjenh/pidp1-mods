// preset.c - the PRESET attribute.
// Each item is a structure reference to a place that the compiler must know, and a value.
// The constant values are merged into the words of the segment.
// A local's other values are stored one by one after that.

#include "bliss.h"
#include "constant.h"
#include "parse.h"
#include "preset.h"
#include "structure.h"

typedef struct PresetWord
{
    int value;                      // the constant fields of the word
    int used;                       // the bits that an item has given
    Node *addressP;                 // an address that fills the word, or NULL
} PresetWord;

typedef struct Preset
{
    const Symbol *symbolP;
    PresetWord *wordsP;
    int words;
    bool isPermanent;
    NodeList *storesP;
} Preset;

// Puts one value in the words, or in the stores that are done when the program runs.
static void
placeValue(Compiler *compP, SourcePos pos, Preset *presetP, Node *placeP, Node *valueP)
{
const Node *addressP;
PresetWord *wordP;
int position;
int size;
int mask;

    addressP = placeP;
    position = 0;
    size = BITS_PER_VALUE;
    if( placeP->kind == NODE_FIELD )
    {
        addressP = placeP->leftP;
        if( !isConstant(placeP->positionP) || !isConstant(placeP->sizeP) )
        {
            addressP = placeP;
        }
        position = signedValue(placeP->positionP->value);
        size = signedValue(placeP->sizeP->value);
    }
    if( (addressP->kind != NODE_NAME) || (addressP->objectP != presetP->symbolP->objectP) )
    {
        reportError(compP, pos, "the place of a PRESET value must be a field of '%s' that the compiler knows",
            presetP->symbolP->nameP);
        return;
    }
    if( (addressP->offset < 0) || (addressP->offset >= presetP->words) )
    {
        reportError(compP, pos, "word %d is outside '%s', which has %d words", addressP->offset,
            presetP->symbolP->nameP, presetP->words);
        return;
    }
    wordP = &presetP->wordsP[addressP->offset];
    mask = ((1 << size) - 1) << position;
    if( wordP->used & mask )
    {
        reportError(compP, pos, "this PRESET gives bits of word %d that it has already given", addressP->offset);
        return;
    }
    wordP->used |= mask;
    if( isConstant(valueP) )
    {
        wordP->value |= (valueP->value << position) & mask;
    }
    else if( isLinkTime(valueP) && (size == BITS_PER_VALUE) )
    {
        wordP->addressP = valueP;
    }
    else if( !presetP->isPermanent )
    {
        appendNode(presetP->storesP, makeAssign(compP, pos, placeP, valueP));
    }
    else if( isLinkTime(valueP) )
    {
        reportError(compP, pos, "an address needs a field of %d bits here", BITS_PER_VALUE);
    }
    else
    {
        reportError(compP, pos, "this value must be a link-time constant");
    }
}

// Returns the items for a segment's words.
static InitItem *
listWords(Compiler *compP, SourcePos pos, const Preset *presetP)
{
InitItem *firstP;
InitItem **lastPP;
const PresetWord *wordP;
int i;

    firstP = NULL;
    lastPP = &firstP;
    for( i = 0; i < presetP->words; i++ )
    {
        wordP = &presetP->wordsP[i];
        *lastPP = newItem(compP, wordP->addressP?wordP->addressP:makeConstant(compP, pos, wordP->value), NULL, 1);
        lastPP = &(*lastPP)->nextP;
    }
    return( firstP );
}

// Parses the items in parentheses of a PRESET, for a name that has its structure.
// Returns the segment's words.
// The values that must be stored when the program runs are added to a list.
InitItem *
parsePreset(Compiler *compP, const Symbol *symbolP, bool isPermanent, NodeList *storesP)
{
Preset preset;
Node *placeP;
Node *valueP;
SourcePos start;
SourcePos pos;

    preset.symbolP = symbolP;
    preset.words = symbolP->shapeP->words;
    preset.wordsP = arenaAlloc(&compP->arena, ((size_t)preset.words + 1) * sizeof(PresetWord));
    preset.isPermanent = isPermanent;
    preset.storesP = storesP;
    start = compP->lexer.token.pos;
    expectToken(compP, '(');
    do
    {
        pos = compP->lexer.token.pos;
        if( compP->lexer.token.code != '[' )
        {
            syntaxError(compP, "'['");
            return( NULL );
        }
        placeP = parseReference(compP, symbolP, makeName(compP, pos, symbolP->objectP));
        expectToken(compP, '=');
        valueP = parseValue(compP);
        if( compP->isRecovering )
        {
            return( NULL );
        }
        // With no size the declaration is wrong, and that is reported there.
        if( preset.words )
        {
            placeValue(compP, pos, &preset, placeP, valueP);
        }
    } while( acceptToken(compP, ',') );
    expectToken(compP, ')');
    return( listWords(compP, start, &preset) );
}
