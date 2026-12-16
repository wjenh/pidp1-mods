// targetarith.h - constant arithmetic in the PDP-1's representations.
// Every constant c1 folds is held as the bit pattern the target would hold,
// never as a host integer, because the PDP-1 is ones' complement.
// An unsigned type's all-ones pattern is a value where a signed type's is -0.

#ifndef TARGETARITH_H
#define TARGETARITH_H

// The integer representations of the target.
typedef enum TaKind
{
    TA_S18,     // int, short and enum, 18-bit ones' complement
    TA_U17,     // a pointer, a byte address of 17 bits
    TA_U18,     // unsigned int and unsigned short, one word of 18 value bits
    TA_S9,      // signed char, 9-bit ones' complement
    TA_U9,      // char and unsigned char, 9 bits
    TA_S36,     // long, 36-bit ones' complement
    TA_U36,     // unsigned long, two words of 36 value bits
    TA_W18,     // __word, 18 raw bits with no arithmetic meaning
    TA_F35,     // double and long double, three words of 35 significant bits
    TA_F27      // float, two words of 27 significant bits, folded as a double
} TaKind;

// Operators.
// Each comment gives what the operator models on the machine.
typedef enum TaOp
{
    TA_ADD,     // add, which never leaves -0
    TA_SUB,     // sub, which leaves -0 only for (-0) - (+0)
    TA_MUL,
    TA_DIV,     // quotient truncated toward zero, provisionally
    TA_MOD,     // remainder taking the dividend's sign, provisionally
    TA_AND,
    TA_OR,
    TA_XOR,
    TA_SHL,     // sal on signed kinds, a logical shift on the rest
    TA_SHR,     // sar on signed kinds, a logical shift on the rest
    TA_NEG,     // cma on signed kinds, so -(+0) is -0
    TA_COMPL
} TaOp;

// The outcome of a folding operation.
typedef enum TaStatus
{
    TA_OK,
    TA_OVERFLOW,    // signed result out of range, the pattern wrapped
    TA_DIVZERO,     // division by zero, the pattern 0 and not to be used
    TA_UNDERFLOW    // a floating literal below the range, read as 0
} TaStatus;

typedef unsigned long long TaBits;

int taWidth(TaKind kind);
int taIsSigned(TaKind kind);
long long taMaxValue(TaKind kind);
int taFromValue(TaKind kind, long long value, TaBits *bitsP);
long long taToValue(TaKind kind, TaBits bits);
int taIsNegZero(TaKind kind, TaBits bits);
TaBits taNormalize(TaKind kind, TaBits bits);
TaBits taConvert(TaKind fromKind, TaBits bits, TaKind toKind);
TaBits taUnary(TaOp op, TaKind kind, TaBits bits);
TaBits taBinary(TaOp op, TaKind kind, TaBits a, TaBits b, TaStatus *statusP);
TaBits taShift(TaOp op, TaKind kind, TaBits a, long long count);
int taCompare(TaKind kind, TaBits a, TaBits b);

// Floating constants (targetfloat.c), a double's three words in one
// TaBits, word 0 in bits 53 to 36, for double and float alike.
int taFloatIsZero(TaBits bits);
int taFloatCompare(TaBits a, TaBits b);
TaBits taFloatNeg(TaBits a);
TaBits taFloatBinary(TaOp op, TaBits a, TaBits b, TaStatus *statusP);
TaBits taFloatToFloat(TaBits a, TaStatus *statusP);
TaBits taFloatFromInt(TaKind fromKind, TaBits bits);
TaBits taFloatToInt(TaBits a, TaKind toKind, TaStatus *statusP);
int taFloatWords(TaBits bits, TaKind kind, unsigned long wordsP[3]);
long double taFloatHost(TaBits bits);
TaStatus taFloatRead(const char *textP, TaKind kind, TaBits *bitsP, int *countP);

#endif
