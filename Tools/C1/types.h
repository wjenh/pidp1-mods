// types.h - c1's type system, the C89 types and C99's _Bool, with the
// PDP-1's sizes.
// Sizes are in chars of 9 bits, and a word is two chars.
// A pointer to a character type, to void, or to an array of them holds a
// byte address.
// Every other pointer holds a word address.

#ifndef TYPES_H
#define TYPES_H

#include "diag.h"
#include "targetarith.h"

#define CHARS_PER_WORD 2
#define BITS_PER_WORD 18

// Type kinds.
// The order of the integer kinds is not their rank.
// typeUsualArith applies the ranks.
typedef enum TypeKind
{
    TY_VOID,
    TY_CHAR,
    TY_SCHAR,
    TY_UCHAR,
    TY_BOOL,        // C99's _Bool, one char holding 0 or 1
    TY_SHORT,
    TY_USHORT,
    TY_INT,
    TY_UINT,
    TY_LONG,
    TY_ULONG,
    TY_WORD,        // the __word extension, 18 raw bits
    TY_ENUM,
    TY_FLOAT,       // two words, 27 significant bits
    TY_DOUBLE,      // three words, 35 significant bits
    TY_LDOUBLE,     // long double, a distinct type with double's representation
    TY_POINTER,
    TY_ARRAY,
    TY_FUNCTION,
    TY_STRUCT,
    TY_UNION
} TypeKind;

// Qualifier bits.
#define Q_CONST 1
#define Q_VOLATILE 2
#define Q_RESTRICT 4    // C99's restrict, on a pointer type only

typedef struct Type Type;
typedef struct Member Member;
typedef struct Tag Tag;
typedef struct Param Param;

// A struct or union member, with its offset in chars.
// A bit-field also has its first bit in the word at its offset, bit 0 being
// the word's high end, and its width.
// An unnamed field has no name, and one of width 0 only ends the word.
struct Member
{
    const char *nameP;
    Type *typeP;
    int offset;
    int isField;
    int bitPos;
    int bitWidth;
    SrcLoc loc;
    Member *nextP;
};

// A struct, union or enum tag, the record its types share, so completing
// the tag completes every type naming it.
struct Tag
{
    const char *nameP;      // NULL for an anonymous tag
    TypeKind kind;          // TY_STRUCT, TY_UNION or TY_ENUM
    int complete;
    int defining;           // its member list is being read
    Member *membersP;
    int size;
    int align;
    SrcLoc loc;
    Type *typeP;            // the unqualified type naming this tag
    int scopeLevel;
};

// A function parameter, with its name and its type after the array and
// function adjustments.
// The name is NULL when the declaration gives none.
struct Param
{
    const char *nameP;
    Type *typeP;
    SrcLoc loc;
    int storage;            // SC_REGISTER or SC_NONE
    Param *nextP;
};

struct Type
{
    TypeKind kind;
    int quals;
    Type *baseP;            // pointer target, array element, function result
    long arrayLen;          // -1 when not given
    Param *paramsP;
    int isPrototype;        // the function type lists its parameters
    int isVariadic;
    int paramCount;
    Tag *tagP;
    Type *unqualP;          // the same type without qualifiers
};

void typeInit(void);
Type *typeBasic(TypeKind kind);
Type *typeQualified(Type *typeP, int quals);
Type *typeUnqualified(Type *typeP);
Type *typePointer(Type *baseP);
Type *typeArray(Type *baseP, long len);
Type *typeFunction(Type *resultP, Param *paramsP, int isPrototype, int isVariadic);
Type *typeTagged(Tag *tagP);
Tag *typeNewTag(TypeKind kind, const char *nameP, SrcLoc loc, int scopeLevel);

int typeIsInteger(Type *typeP);
int typeIsFloating(Type *typeP);
int typeIsIntArith(Type *typeP);
int typeIsArithmetic(Type *typeP);
int typeIsScalar(Type *typeP);
int typeIsPointer(Type *typeP);
int typeIsCharacter(Type *typeP);
int typeIsByte(Type *typeP);
int typeIsVoid(Type *typeP);
int typeIsStructOrUnion(Type *typeP);
int typeIsObjectPointer(Type *typeP);
int typeIsFunctionPointer(Type *typeP);
int typeIsVoidPointer(Type *typeP);
int typeIsByteAddressed(Type *typeP);
int typeIsComplete(Type *typeP);
int typeIsUnsigned(Type *typeP);

int typeSize(Type *typeP);
int typeAlign(Type *typeP);
int typeBits(Type *typeP);
TaKind typeTaKind(Type *typeP);

Type *typePromote(Type *typeP);
Type *typeUsualArith(Type *aP, Type *bP);
int typeCompatible(Type *aP, Type *bP);
Type *typeComposite(Type *aP, Type *bP);

void typeLayoutTag(Tag *tagP);
const char *typeName(Type *typeP);

Member *typeNamedMember(Member *mP);
int typeFieldMaxWidth(Type *typeP);
int typeIsPartField(const Member *mP);
int typeFieldShift(const Member *mP);
TaBits typeFieldMask(const Member *mP);

#endif
