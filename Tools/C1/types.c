// types.c - c1's type system.
// The basic types are singletons.
// Derived types are made fresh each time and compared structurally.
// A struct, union or enum type points to its Tag, which holds the members
// and the layout, so a forward reference becomes complete when the tag's
// definition is read.
//
// The target's sizes are in chars of 9 bits.
// char and _Bool are 1.
// short, int, unsigned, enum, __word and every pointer are 2, one word.
// long and float are 4, and double and long double are 6.
// A char or _Bool member is placed on any half word.
// Every other member, and every struct, starts on a word, since a pointer
// to a non-character type is a word address.

#include <stdio.h>
#include <string.h>

#include "types.h"
#include "tree.h"

#define NAME_BUF 512

static Type *gBasicP[TY_UNION + 1];

// Creates the singleton basic types.
void
typeInit(void)
{
int kind;

    for( kind = TY_VOID; kind <= TY_LDOUBLE; kind++ )
    {
        gBasicP[kind] = treeAlloc(sizeof(Type));
        gBasicP[kind]->kind = (TypeKind)kind;
        gBasicP[kind]->arrayLen = -1;
        gBasicP[kind]->unqualP = gBasicP[kind];
    }
}

// Returns the unqualified basic type of the kind.
Type *
typeBasic(TypeKind kind)
{
    return gBasicP[kind];
}

// Returns the type with quals added to its qualifiers.
// An array's qualifiers belong to its elements, as C says.
Type *
typeQualified(Type *typeP, int quals)
{
Type *newP;

    if( (quals == 0) || ((typeP->quals | quals) == typeP->quals) )
    {
        return typeP;
    }
    if( typeP->kind == TY_ARRAY )
    {
        return typeArray(typeQualified(typeP->baseP, quals), typeP->arrayLen);
    }
    newP = treeAlloc(sizeof(Type));
    *newP = *typeP;
    newP->quals = (typeP->quals | quals);
    newP->unqualP = typeP->unqualP;
    return newP;
}

// Returns the type without its qualifiers.
Type *
typeUnqualified(Type *typeP)
{
    if( typeP->quals == 0 )
    {
        return typeP;
    }
    return typeP->unqualP;
}

// Returns a new derived type of the kind, with base baseP.
static Type *
typeDerived(TypeKind kind, Type *baseP)
{
Type *newP;

    newP = treeAlloc(sizeof(Type));
    newP->kind = kind;
    newP->baseP = baseP;
    newP->arrayLen = -1;
    newP->unqualP = newP;
    return newP;
}

// Returns a pointer to baseP.
Type *
typePointer(Type *baseP)
{
    return typeDerived(TY_POINTER, baseP);
}

// Returns an array of len baseP elements, len -1 when not given.
Type *
typeArray(Type *baseP, long len)
{
Type *newP;

    newP = typeDerived(TY_ARRAY, baseP);
    newP->arrayLen = len;
    return newP;
}

// Returns a function returning resultP.
// A non-prototype type, isPrototype 0, has no parameter list, except the
// names of an old-style definition.
Type *
typeFunction(Type *resultP, Param *paramsP, int isPrototype, int isVariadic)
{
Type *newP;
Param *pP;

    newP = typeDerived(TY_FUNCTION, resultP);
    newP->paramsP = paramsP;
    newP->isPrototype = isPrototype;
    newP->isVariadic = isVariadic;
    for( pP = paramsP; pP; pP = pP->nextP )
    {
        newP->paramCount++;
    }
    return newP;
}

// Returns the unqualified type that names a tag.
Type *
typeTagged(Tag *tagP)
{
    return tagP->typeP;
}

// Returns a new tag, incomplete, with its type.
Tag *
typeNewTag(TypeKind kind, const char *nameP, SrcLoc loc, int scopeLevel)
{
Tag *tagP;
Type *typeP;

    tagP = treeAlloc(sizeof(Tag));
    tagP->nameP = nameP;
    tagP->kind = kind;
    tagP->loc = loc;
    tagP->scopeLevel = scopeLevel;
    tagP->size = -1;
    tagP->align = CHARS_PER_WORD;
    typeP = typeDerived(kind, NULL);
    typeP->tagP = tagP;
    tagP->typeP = typeP;
    return tagP;
}

// Returns nonzero for the integer types, enum and __word included.
int
typeIsInteger(Type *typeP)
{
    return ( (typeP->kind >= TY_CHAR) && (typeP->kind <= TY_ENUM) );
}

// Returns nonzero for float, double and long double.
int
typeIsFloating(Type *typeP)
{
    return ( (typeP->kind >= TY_FLOAT) && (typeP->kind <= TY_LDOUBLE) );
}

// Returns nonzero for the integer types with arithmetic, all but __word.
int
typeIsIntArith(Type *typeP)
{
    return ( typeIsInteger(typeP) && (typeP->kind != TY_WORD) );
}

// Returns nonzero for the arithmetic types.
// __word is not one, since it has no arithmetic.
int
typeIsArithmetic(Type *typeP)
{
    return ( typeIsIntArith(typeP) || typeIsFloating(typeP) );
}

// Returns nonzero for the scalar types, which are the integers, __word, the
// floating types and pointers.
int
typeIsScalar(Type *typeP)
{
    return ( typeIsInteger(typeP) || typeIsFloating(typeP) || (typeP->kind == TY_POINTER) );
}

// Returns nonzero for a pointer type.
int
typeIsPointer(Type *typeP)
{
    return ( typeP->kind == TY_POINTER );
}

// Returns nonzero for char, signed char and unsigned char.
int
typeIsCharacter(Type *typeP)
{
    return ( (typeP->kind == TY_CHAR) || (typeP->kind == TY_SCHAR) || (typeP->kind == TY_UCHAR) );
}

// Returns nonzero for the one-char types, the character types and _Bool.
// They are laid out, addressed and loaded alike, but only the character
// types are text.
int
typeIsByte(Type *typeP)
{
    return ( typeIsCharacter(typeP) || (typeP->kind == TY_BOOL) );
}

// Returns nonzero for void, qualified or not.
int
typeIsVoid(Type *typeP)
{
    return ( typeP->kind == TY_VOID );
}

// Returns nonzero for a struct or union type.
int
typeIsStructOrUnion(Type *typeP)
{
    return ( (typeP->kind == TY_STRUCT) || (typeP->kind == TY_UNION) );
}

// Returns nonzero for a pointer to an object or incomplete type, not to a
// function.
int
typeIsObjectPointer(Type *typeP)
{
    return ( (typeP->kind == TY_POINTER) && (typeP->baseP->kind != TY_FUNCTION) );
}

// Returns nonzero for a pointer to a function.
int
typeIsFunctionPointer(Type *typeP)
{
    return ( (typeP->kind == TY_POINTER) && (typeP->baseP->kind == TY_FUNCTION) );
}

// Returns nonzero for a pointer to void, qualified or not.
int
typeIsVoidPointer(Type *typeP)
{
    return ( (typeP->kind == TY_POINTER) && (typeP->baseP->kind == TY_VOID) );
}

// Returns nonzero when a pointer of this type holds a byte address, because
// its target, arrays stripped, is a character type, _Bool or void.
// Everything else a pointer can point to starts on a word.
int
typeIsByteAddressed(Type *typeP)
{
Type *targetP;

    if( typeP->kind != TY_POINTER )
    {
        return 0;
    }
    targetP = typeP->baseP;
    while( targetP->kind == TY_ARRAY )
    {
        targetP = targetP->baseP;
    }
    return ( typeIsByte(targetP) || (targetP->kind == TY_VOID) );
}

// Returns nonzero when the type's size is known.
int
typeIsComplete(Type *typeP)
{
    return ( typeSize(typeP) >= 0 );
}

// Returns nonzero for the unsigned integer types.
// Plain char is unsigned here.
int
typeIsUnsigned(Type *typeP)
{
    switch( typeP->kind )
    {
    case TY_CHAR:
    case TY_UCHAR:
    case TY_BOOL:
    case TY_USHORT:
    case TY_UINT:
    case TY_ULONG:
    case TY_WORD:
        return 1;
    default:
        return 0;
    }
}

// Returns the size in chars, or -1 for an incomplete type, void and functions.
int
typeSize(Type *typeP)
{
int elemSize;

    switch( typeP->kind )
    {
    case TY_CHAR:
    case TY_SCHAR:
    case TY_UCHAR:
    case TY_BOOL:
        return 1;
    case TY_SHORT:
    case TY_USHORT:
    case TY_INT:
    case TY_UINT:
    case TY_WORD:
    case TY_ENUM:
    case TY_POINTER:
        return CHARS_PER_WORD;
    case TY_LONG:
    case TY_ULONG:
    case TY_FLOAT:
        return ( 2 * CHARS_PER_WORD );
    case TY_DOUBLE:
    case TY_LDOUBLE:
        return ( 3 * CHARS_PER_WORD );
    case TY_ARRAY:
        if( typeP->arrayLen < 0 )
        {
            return -1;
        }
        elemSize = typeSize(typeP->baseP);
        if( elemSize < 0 )
        {
            return -1;
        }
        return (int)(typeP->arrayLen * elemSize);
    case TY_STRUCT:
    case TY_UNION:
        if( !typeP->tagP->complete )
        {
            return -1;
        }
        return typeP->tagP->size;
    default:
        return -1;
    }
}

// Returns the alignment in chars, 1 for the one-char types and arrays of
// them and a word for everything else.
int
typeAlign(Type *typeP)
{
    if( typeP->kind == TY_ARRAY )
    {
        return typeAlign(typeP->baseP);
    }
    if( typeIsByte(typeP) )
    {
        return 1;
    }
    return CHARS_PER_WORD;
}

// Returns the width in bits of an integer type's storage.
int
typeBits(Type *typeP)
{
    if( typeIsByte(typeP) )
    {
        return 9;
    }
    if( (typeP->kind == TY_LONG) || (typeP->kind == TY_ULONG) )
    {
        return 36;
    }
    return 18;
}

// Returns the representation of an integer or pointer type's values.
// A pointer folds as its word, all 18 bits, since an integer cast to one
// keeps its bits, and unsigned int has all 18 bits.
TaKind
typeTaKind(Type *typeP)
{
    switch( typeP->kind )
    {
    case TY_CHAR:
    case TY_UCHAR:
    case TY_BOOL:
        return TA_U9;
    case TY_SCHAR:
        return TA_S9;
    case TY_USHORT:
    case TY_UINT:
        return TA_U18;
    case TY_POINTER:
        return TA_W18;
    case TY_LONG:
        return TA_S36;
    case TY_ULONG:
        return TA_U36;
    case TY_WORD:
        return TA_W18;
    case TY_FLOAT:
        return TA_F27;
    case TY_DOUBLE:
    case TY_LDOUBLE:
        return TA_F35;
    default:
        return TA_S18;
    }
}

// Returns the type after the integer promotion.
// Every type narrower than int becomes int, and unsigned short, whose 18
// bits int cannot hold, becomes unsigned int.
Type *
typePromote(Type *typeP)
{
    switch( typeP->kind )
    {
    case TY_CHAR:
    case TY_SCHAR:
    case TY_UCHAR:
    case TY_BOOL:
    case TY_SHORT:
    case TY_ENUM:
        return typeBasic(TY_INT);
    case TY_USHORT:
        return typeBasic(TY_UINT);
    default:
        return typeUnqualified(typeP);
    }
}

// Returns the type of the usual arithmetic conversions of two operands.
// Notes:
// - A floating type wins, the wider first, and then the integer rules apply.
// - long holds every unsigned int value, so long with unsigned is long.
// - __word with anything is __word, which only the bitwise operators reach.
Type *
typeUsualArith(Type *aP, Type *bP)
{
    if( (aP->kind == TY_LDOUBLE) || (bP->kind == TY_LDOUBLE) )
    {
        return typeBasic(TY_LDOUBLE);
    }
    if( (aP->kind == TY_DOUBLE) || (bP->kind == TY_DOUBLE) )
    {
        return typeBasic(TY_DOUBLE);
    }
    if( (aP->kind == TY_FLOAT) || (bP->kind == TY_FLOAT) )
    {
        return typeBasic(TY_FLOAT);
    }
    aP = typePromote(aP);
    bP = typePromote(bP);
    if( (aP->kind == TY_WORD) || (bP->kind == TY_WORD) )
    {
        return typeBasic(TY_WORD);
    }
    if( (aP->kind == TY_ULONG) || (bP->kind == TY_ULONG) )
    {
        return typeBasic(TY_ULONG);
    }
    if( (aP->kind == TY_LONG) || (bP->kind == TY_LONG) )
    {
        return typeBasic(TY_LONG);
    }
    if( (aP->kind == TY_UINT) || (bP->kind == TY_UINT) )
    {
        return typeBasic(TY_UINT);
    }
    return typeBasic(TY_INT);
}

// Returns nonzero when the type may stand for itself after the default
// argument promotions, as a non-prototype declaration needs of a
// prototype's parameters.
// float promotes to double.
static int
typePromotesToSelf(Type *typeP)
{
Type *promotedP;

    if( typeUnqualified(typeP)->kind == TY_FLOAT )
    {
        return 0;
    }
    promotedP = typePromote(typeP);
    return ( typeUnqualified(typeP)->kind == promotedP->kind );
}

// Returns nonzero when two function types are compatible.
static int
typeFunctionsCompatible(Type *aP, Type *bP)
{
Param *paP;
Param *pbP;
Param *pP;
Type *protoP;

    if( !typeCompatible(aP->baseP, bP->baseP) )
    {
        return 0;
    }
    if( aP->isPrototype && bP->isPrototype )
    {
        if( (aP->paramCount != bP->paramCount) || (aP->isVariadic != bP->isVariadic) )
        {
            return 0;
        }
        for( paP = aP->paramsP, pbP = bP->paramsP; paP && pbP; paP = paP->nextP, pbP = pbP->nextP )
        {
            if( !typeCompatible(typeUnqualified(paP->typeP), typeUnqualified(pbP->typeP)) )
            {
                return 0;
            }
        }
        return 1;
    }
    if( !aP->isPrototype && !bP->isPrototype )
    {
        return 1;
    }
    protoP = aP->isPrototype?aP:bP;
    if( protoP->isVariadic )
    {
        return 0;
    }
    for( pP = protoP->paramsP; pP; pP = pP->nextP )
    {
        if( !typePromotesToSelf(pP->typeP) )
        {
            return 0;
        }
    }
    return 1;
}

// Returns nonzero when the two types are compatible (C89 3.1.2.6),
// qualifiers included.
int
typeCompatible(Type *aP, Type *bP)
{
TypeKind ka;
TypeKind kb;

    if( aP == bP )
    {
        return 1;
    }
    if( aP->quals != bP->quals )
    {
        return 0;
    }
    ka = aP->kind;
    kb = bP->kind;
    // An enum is compatible with int, the type that holds its values.
    if( ka == TY_ENUM )
    {
        ka = TY_INT;
    }
    if( kb == TY_ENUM )
    {
        kb = TY_INT;
    }
    if( (aP->kind == TY_ENUM) && (bP->kind == TY_ENUM) )
    {
        return ( aP->tagP == bP->tagP );
    }
    if( ka != kb )
    {
        return 0;
    }
    switch( ka )
    {
    case TY_POINTER:
        return typeCompatible(aP->baseP, bP->baseP);
    case TY_ARRAY:
        if( (aP->arrayLen >= 0) && (bP->arrayLen >= 0) && (aP->arrayLen != bP->arrayLen) )
        {
            return 0;
        }
        return typeCompatible(aP->baseP, bP->baseP);
    case TY_FUNCTION:
        return typeFunctionsCompatible(aP, bP);
    case TY_STRUCT:
    case TY_UNION:
        return ( aP->tagP == bP->tagP );
    default:
        return 1;
    }
}

// Returns the composite of two compatible types, taking an array's known
// length and a function's prototype.
Type *
typeComposite(Type *aP, Type *bP)
{
Type *newP;

    if( (aP->kind == TY_ARRAY) && (bP->kind == TY_ARRAY) )
    {
        if( aP->arrayLen < 0 )
        {
            return bP;
        }
        return aP;
    }
    if( (aP->kind == TY_FUNCTION) && (bP->kind == TY_FUNCTION) )
    {
        if( !aP->isPrototype && bP->isPrototype )
        {
            return bP;
        }
        return aP;
    }
    if( (aP->kind == TY_POINTER) && (bP->kind == TY_POINTER) )
    {
        newP = typePointer(typeComposite(aP->baseP, bP->baseP));
        return typeQualified(newP, aP->quals);
    }
    return aP;
}

// Lays out a struct or union whose members are all known, setting offsets,
// size and alignment.
// A struct always starts on a word and its size is whole words, so a
// pointer to it can be a word address and an array of it stays aligned.
void
typeLayoutTag(Tag *tagP)
{
Member *mP;
int offset;
int size;
int align;
int memberSize;
int fieldWord;      // the offset of the word fields are filling, or -1
int fieldBits;      // the bits of that word they have taken

    offset = 0;
    size = 0;
    fieldWord = -1;
    fieldBits = 0;
    for( mP = tagP->membersP; mP; mP = mP->nextP )
    {
        if( mP->isField )
        {
            // Fields pack a word from its high end, in order.
            // A field that does not fit what is left starts the next word,
            // and an unnamed field of width 0 ends the word.
            // A union's fields each start at its first word.
            if( tagP->kind == TY_UNION )
            {
                mP->offset = 0;
                mP->bitPos = 0;
                if( (mP->bitWidth > 0) && (size < CHARS_PER_WORD) )
                {
                    size = CHARS_PER_WORD;
                }
                continue;
            }
            if( mP->bitWidth == 0 )
            {
                mP->offset = (fieldWord >= 0)?fieldWord:((((offset + CHARS_PER_WORD) - 1) / CHARS_PER_WORD) * CHARS_PER_WORD);
                mP->bitPos = (fieldWord >= 0)?fieldBits:0;
                fieldWord = -1;
                continue;
            }
            if( (fieldWord < 0) || ((fieldBits + mP->bitWidth) > BITS_PER_WORD) )
            {
                offset = ((((offset + CHARS_PER_WORD) - 1) / CHARS_PER_WORD) * CHARS_PER_WORD);
                fieldWord = offset;
                fieldBits = 0;
                offset = (offset + CHARS_PER_WORD);
                size = offset;
            }
            mP->offset = fieldWord;
            mP->bitPos = fieldBits;
            fieldBits = (fieldBits + mP->bitWidth);
            continue;
        }
        // The member after a field starts past the field's word, which
        // offset is already beyond.
        fieldWord = -1;
        memberSize = typeSize(mP->typeP);
        if( memberSize < 0 )
        {
            memberSize = 0;
        }
        align = typeAlign(mP->typeP);
        if( tagP->kind == TY_UNION )
        {
            mP->offset = 0;
            if( memberSize > size )
            {
                size = memberSize;
            }
        }
        else
        {
            offset = (((offset + align) - 1) / align) * align;
            mP->offset = offset;
            offset = (offset + memberSize);
            size = offset;
        }
    }
    tagP->align = CHARS_PER_WORD;
    tagP->size = (((size + CHARS_PER_WORD) - 1) / CHARS_PER_WORD) * CHARS_PER_WORD;
    tagP->complete = 1;
}

// Returns the first named member at or after mP, or NULL.
// An unnamed bit-field has no initializer and no designator names it (C99
// 6.7.8p9).
Member *
typeNamedMember(Member *mP)
{
    while( mP && !mP->nameP )
    {
        mP = mP->nextP;
    }
    return mP;
}

// Returns the widest a bit-field of the type may be, or 0 when no field may
// have the type.
// int, signed int and unsigned int allow 18 bits, _Bool one.
int
typeFieldMaxWidth(Type *typeP)
{
    switch( typeUnqualified(typeP)->kind )
    {
    case TY_INT:
    case TY_UINT:
        return BITS_PER_WORD;
    case TY_BOOL:
        return 1;
    default:
        return 0;
    }
}

// Returns nonzero for a bit-field that holds part of its word, read by a
// shift and a mask and written into the word's other bits.
// A field of 18 bits is read and written as an int member is.
int
typeIsPartField(const Member *mP)
{
    return ( mP && mP->isField && (mP->bitWidth > 0) && (mP->bitWidth < BITS_PER_WORD) );
}

// Returns the places a bit-field's value is shifted left to its bits in the
// word.
int
typeFieldShift(const Member *mP)
{
    return ((BITS_PER_WORD - mP->bitPos) - mP->bitWidth);
}

// Returns a bit-field's bits in its word.
TaBits
typeFieldMask(const Member *mP)
{
    return ((((TaBits)1 << mP->bitWidth) - 1) << typeFieldShift(mP));
}

// Writes the qualifier words into bufP, each followed by a space.
static void
typeQualText(int quals, char *bufP)
{
    bufP[0] = '\0';
    if( quals & Q_CONST )
    {
        strcat(bufP, "const ");
    }
    if( quals & Q_VOLATILE )
    {
        strcat(bufP, "volatile ");
    }
    if( quals & Q_RESTRICT )
    {
        strcat(bufP, "restrict ");
    }
}

// Returns the name of a basic type or tag.
static const char *
typeBaseName(Type *typeP, char *tmpP)
{
    switch( typeP->kind )
    {
    case TY_VOID:
        return "void";
    case TY_CHAR:
        return "char";
    case TY_SCHAR:
        return "signed char";
    case TY_UCHAR:
        return "unsigned char";
    case TY_BOOL:
        return "_Bool";
    case TY_SHORT:
        return "short";
    case TY_USHORT:
        return "unsigned short";
    case TY_INT:
        return "int";
    case TY_UINT:
        return "unsigned int";
    case TY_LONG:
        return "long";
    case TY_ULONG:
        return "unsigned long";
    case TY_WORD:
        return "__word";
    case TY_FLOAT:
        return "float";
    case TY_DOUBLE:
        return "double";
    case TY_LDOUBLE:
        return "long double";
    case TY_ENUM:
    case TY_STRUCT:
    case TY_UNION:
        snprintf(tmpP, NAME_BUF, "%s %s",
            (typeP->kind == TY_ENUM)?"enum":((typeP->kind == TY_STRUCT)?"struct":"union"),
            typeP->tagP->nameP?typeP->tagP->nameP:"<anonymous>");
        return tmpP;
    default:
        return "?";
    }
}

// Writes the C spelling of typeP around the declarator text innerP into
// outP.
// The declarator grows outward from the name, as C reads it.
static void
typeSpell(Type *typeP, const char *innerP, char *outP)
{
char innerBuf[NAME_BUF];
char qualBuf[32];
char tmpBuf[NAME_BUF];
char numBuf[32];
Param *pP;
int baseIsDeclarator;

    switch( typeP->kind )
    {
    case TY_POINTER:
        typeQualText(typeP->quals, qualBuf);
        if( qualBuf[0] && innerP[0] )
        {
            snprintf(innerBuf, sizeof(innerBuf), "*%s%s", qualBuf, innerP);
        }
        else if( qualBuf[0] )
        {
            qualBuf[strlen(qualBuf) - 1] = '\0';
            snprintf(innerBuf, sizeof(innerBuf), "*%s", qualBuf);
        }
        else
        {
            snprintf(innerBuf, sizeof(innerBuf), "*%s", innerP);
        }
        baseIsDeclarator = ( (typeP->baseP->kind == TY_ARRAY) || (typeP->baseP->kind == TY_FUNCTION) );
        if( baseIsDeclarator )
        {
            snprintf(tmpBuf, sizeof(tmpBuf), "(%s)", innerBuf);
            typeSpell(typeP->baseP, tmpBuf, outP);
        }
        else
        {
            typeSpell(typeP->baseP, innerBuf, outP);
        }
        return;
    case TY_ARRAY:
        if( typeP->arrayLen >= 0 )
        {
            snprintf(numBuf, sizeof(numBuf), "%ld", typeP->arrayLen);
        }
        else
        {
            numBuf[0] = '\0';
        }
        snprintf(innerBuf, sizeof(innerBuf), "%s[%s]", innerP, numBuf);
        typeSpell(typeP->baseP, innerBuf, outP);
        return;
    case TY_FUNCTION:
        snprintf(innerBuf, sizeof(innerBuf), "%s(", innerP);
        if( typeP->isPrototype && !typeP->paramsP )
        {
            strncat(innerBuf, "void", sizeof(innerBuf) - strlen(innerBuf) - 1);
        }
        if( typeP->isPrototype )
        {
            for( pP = typeP->paramsP; pP; pP = pP->nextP )
            {
                typeSpell(pP->typeP, "", tmpBuf);
                strncat(innerBuf, tmpBuf, sizeof(innerBuf) - strlen(innerBuf) - 1);
                if( pP->nextP )
                {
                    strncat(innerBuf, ", ", sizeof(innerBuf) - strlen(innerBuf) - 1);
                }
            }
            if( typeP->isVariadic )
            {
                strncat(innerBuf, ", ...", sizeof(innerBuf) - strlen(innerBuf) - 1);
            }
        }
        strncat(innerBuf, ")", sizeof(innerBuf) - strlen(innerBuf) - 1);
        typeSpell(typeP->baseP, innerBuf, outP);
        return;
    default:
        typeQualText(typeP->quals, qualBuf);
        if( innerP[0] )
        {
            snprintf(outP, NAME_BUF, "%s%s %s", qualBuf, typeBaseName(typeP, tmpBuf), innerP);
        }
        else
        {
            snprintf(outP, NAME_BUF, "%s%s", qualBuf, typeBaseName(typeP, tmpBuf));
        }
        return;
    }
}

// Returns the C spelling of a type as a fresh string, as diagnostics and
// the tree dump show it, such as "int", "char *" or "int (*)(int)".
const char *
typeName(Type *typeP)
{
char buf[NAME_BUF];

    typeSpell(typeP, "", buf);
    return treeStrdup(buf);
}
