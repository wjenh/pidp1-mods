// constant.h - the PDP-1's arithmetic on constants, and the words of strings.

#ifndef _CONSTANT_H
#define _CONSTANT_H

#include "lex.h"
#include "tree.h"

typedef enum FoldStatus
{
    FOLD_GOOD,
    FOLD_OVERFLOW,                  // the result is what the machine leaves
    FOLD_ZERO_DIVIDE                // the result is 0
} FoldStatus;

int signedValue(int bits);
int signedBits(int number);
int foldNegate(int bits);
int foldBinary(Operator op, int left, int right, FoldStatus *statusP);
int foldField(int bits, int position, int size, bool isSigned);
int packString(struct Compiler *compP, const Token *tokenP, int **wordsPP);

#endif
