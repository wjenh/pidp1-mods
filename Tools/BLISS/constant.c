// constant.c - the PDP-1's arithmetic on constants, and the words of strings.
// A constant is held as its 18 bits in the low bits of an int.
// Negative numbers are 1's complement, so 0777777 is minus zero.
// The rules are those of the code that c1 makes, so that an expression has the same
// value whether it is folded here or evaluated by the program.

#include <ctype.h>

#include "bliss.h"
#include "constant.h"

#define FIODEC_LOWER 072
#define FIODEC_UPPER 074
#define FIODEC_STOP 013
#define FIODEC_IS_LOWER 0100
#define FIODEC_IS_UPPER 0200
#define FIODEC_CASES 0300           // both bits mark a character that has no code

// The FIODEC code of each ASCII character with the case it needs, if any.
static const unsigned char gFiodec[128] =
{
    0300, 0300, 0300, 0300, 0300, 0300, 0300, 0300,
    0075, 0036, 0077, 0300, 0300, 0300, 0300, 0300,     // backspace, tab, newline
    0300, 0300, 0300, 0300, 0300, 0300, 0300, 0300,
    0300, 0300, 0300, 0300, 0300, 0300, 0300, 0300,
    0000, 0205, 0201, 0204, 0300, 0300, 0206, 0202,     // space ! " # $ % & '
    0157, 0155, 0273, 0254, 0133, 0154, 0173, 0121,     // ( ) * + , - . /
    0120, 0101, 0102, 0103, 0104, 0105, 0106, 0107,     // 0 to 7
    0110, 0111, 0300, 0300, 0207, 0233, 0210, 0221,     // 8 9 : ; < = > ?
    0140, 0261, 0262, 0263, 0264, 0265, 0266, 0267,     // @ A to G
    0270, 0271, 0241, 0242, 0243, 0244, 0245, 0246,     // H to O
    0247, 0250, 0251, 0222, 0223, 0224, 0225, 0226,     // P to W
    0227, 0230, 0231, 0257, 0220, 0255, 0211, 0240,     // X Y Z [ \ ] ^ _
    0156, 0161, 0162, 0163, 0164, 0165, 0166, 0167,     // ` a to g
    0170, 0171, 0141, 0142, 0143, 0144, 0145, 0146,     // h to o
    0147, 0150, 0151, 0122, 0123, 0124, 0125, 0126,     // p to w
    0127, 0130, 0131, 0300, 0256, 0300, 0203, 0300      // x y z { | } ~
};

// Returns the number that 18 bits hold.
// Minus zero is 0.
int
signedValue(int bits)
{
    return( (bits & SIGN_BIT)?-(~bits & WORD_MASK):bits );
}

// Returns the 18 bits of a number from -131071 to 131071.
int
signedBits(int number)
{
    return( (number < 0)?(~-number & WORD_MASK):number );
}

// Returns the 18 bits of a sum, carried end around.
// It is never minus zero.
static int
wrapSum(int sum)
{
int bits;

    bits = sum % WORD_MASK;
    return( (bits < 0)?(bits + WORD_MASK):bits );
}

// Returns the 18 bits of minus the number, never minus zero.
int
foldNegate(int bits)
{
    return( wrapSum(-signedValue(bits)) );
}

// Returns the 18 bits of a shift, to the left if the count is positive.
// A left shift brings in zeros and a right shift copies the sign.
static int
foldShift(int bits, int count)
{
    if( count >= BITS_PER_VALUE )
    {
        return( 0 );
    }
    if( count >= 0 )
    {
        return( (int)((unsigned int)bits << count) & WORD_MASK );
    }
    count = (count < -BITS_PER_VALUE)?BITS_PER_VALUE:-count;
    return( ((bits & SIGN_BIT)?((bits | ~WORD_MASK) >> count):(bits >> count)) & WORD_MASK );
}

// Returns the 18 bits of an operator's result, and stores its status.
int
foldBinary(Operator op, int left, int right, FoldStatus *statusP)
{
long long product;
int a;
int b;
int number;

    *statusP = FOLD_GOOD;
    a = signedValue(left);
    b = signedValue(right);
    switch( op )
    {
    case OP_ADD:
    case OP_SUB:
        number = (op == OP_ADD)?(a + b):(a - b);
        *statusP = ((number > MAX_SIGNED) || (number < -MAX_SIGNED))?FOLD_OVERFLOW:FOLD_GOOD;
        return( wrapSum(number) );
    case OP_MUL:
        // The low 17 bits of the product, with its sign.
        product = (long long)a * b;
        *statusP = ((product > MAX_SIGNED) || (product < -MAX_SIGNED))?FOLD_OVERFLOW:FOLD_GOOD;
        number = (int)(((product < 0)?-product:product) & MAX_SIGNED);
        return( signedBits((product < 0)?-number:number) );
    case OP_DIV:
    case OP_MOD:
        if( b == 0 )
        {
            *statusP = FOLD_ZERO_DIVIDE;
            return( 0 );
        }
        return( signedBits((op == OP_DIV)?(a / b):(a % b)) );
    case OP_SHIFT:
        return( foldShift(left, b) );
    case OP_EQL:
        return( left == right );
    case OP_NEQ:
        return( left != right );
    case OP_LSS:
        return( a < b );
    case OP_LEQ:
        return( a <= b );
    case OP_GTR:
        return( a > b );
    case OP_GEQ:
        return( a >= b );
    case OP_LSSU:
        return( left < right );
    case OP_LEQU:
        return( left <= right );
    case OP_GTRU:
        return( left > right );
    case OP_GEQU:
        return( left >= right );
    case OP_AND:
        return( left & right );
    case OP_OR:
        return( left | right );
    case OP_XOR:
        return( left ^ right );
    case OP_EQV:
        return( ~(left ^ right) & WORD_MASK );
    case OP_ADDU:
        return( (left + right) & WORD_MASK );
    case OP_SUBU:
        return( (left - right) & WORD_MASK );
    }
    return( 0 );
}

// Returns the 18 bits of a field of a word.
int
foldField(int bits, int position, int size, bool isSigned)
{
int mask;

    mask = (1 << size) - 1;
    bits = (bits >> position) & mask;
    if( isSigned && (size > 0) && (bits & (1 << (size - 1))) )
    {
        bits |= (WORD_MASK & ~mask);
    }
    return( bits );
}

// Adds one 6-bit code to the words, three to a word.
static void
putCode(int *wordsP, int *countP, int code)
{
    wordsP[*countP / 3] |= (code << (6 * (2 - (*countP % 3))));
    (*countP)++;
}

// Packs FIODEC codes three to a word with the case shifts that they need.
// At least one stop code ends them, and more fill the last word.
// Returns how many words there are.
static int
packFiodec(Compiler *compP, const Token *tokenP, int *wordsP)
{
size_t i;
int c;
int entry;
int current;
int count;

    count = 0;
    current = 0;
    for( i = 0; i < tokenP->length; i++ )
    {
        c = (unsigned char)tokenP->textP[i];
        entry = (c < 128)?gFiodec[c]:FIODEC_CASES;
        if( (entry & FIODEC_CASES) == FIODEC_CASES )
        {
            reportError(compP, tokenP->pos, "'%c' is not a FIODEC character", c);
            continue;
        }
        if( (entry & FIODEC_CASES) && ((entry & FIODEC_CASES) != current) )
        {
            current = entry & FIODEC_CASES;
            putCode(wordsP, &count, (current == FIODEC_IS_LOWER)?FIODEC_LOWER:FIODEC_UPPER);
        }
        putCode(wordsP, &count, entry & ~FIODEC_CASES);
    }
    do
    {
        putCode(wordsP, &count, FIODEC_STOP);
    } while( count % 3 );
    return( count / 3 );
}

// Returns a character's Radix-50 code, or -1 if it has none.
static int
radix50Code(int c)
{
    c = toupper(c);
    if( isdigit(c) )
    {
        return( (c - '0') + 1 );
    }
    if( (c >= 'A') && (c <= 'Z') )
    {
        return( (c - 'A') + 11 );
    }
    switch( c )
    {
    case ' ':
        return( 0 );
    case '.':
        return( 37 );
    case '$':
        return( 38 );
    case '%':
        return( 39 );
    default:
        return( -1 );
    }
}

// Packs Radix-50 characters three to a word.
// The last three have spaces before them if there are fewer.
// Returns how many words there are.
static int
packRadix50(Compiler *compP, const Token *tokenP, int *wordsP)
{
size_t i;
int code;

    for( i = 0; i < tokenP->length; i++ )
    {
        if( (code = radix50Code((unsigned char)tokenP->textP[i])) < 0 )
        {
            reportError(compP, tokenP->pos, "'%c' is not a Radix-50 character", tokenP->textP[i]);
            code = 0;
        }
        wordsP[i / 3] = (wordsP[i / 3] * 40) + code;
    }
    return( (int)((tokenP->length + 2) / 3) );
}

// Stores the address of a string's words, and returns how many there are.
int
packString(Compiler *compP, const Token *tokenP, int **wordsPP)
{
int *wordsP;
size_t i;

    // A FIODEC character is at most two codes, and a stop code follows the last.
    wordsP = arenaAlloc(&compP->arena, (tokenP->length + 2) * sizeof(int));
    *wordsPP = wordsP;
    if( tokenP->stringKind == STRING_FIODEC )
    {
        return( packFiodec(compP, tokenP, wordsP) );
    }
    if( tokenP->stringKind == STRING_RAD50 )
    {
        return( packRadix50(compP, tokenP, wordsP) );
    }
    for( i = 0; i < tokenP->length; i++ )
    {
        wordsP[i / 2] |= ((unsigned char)tokenP->textP[i] << ((i & 1)?0:9));
    }
    return( (int)((tokenP->length + ((tokenP->stringKind == STRING_ASCIZ)?2:1)) / 2) );
}
