// fiodec.c - FIODEC for c1, the ASCII-to-FIODEC table and the packing of a
// __fiodec literal.
//
// A block is three 6-bit codes a word, the first in the top bits.
// Its first cased character is preceded by that character's shift,
// whatever case the typewriter was left in, and a shift is inserted
// wherever the case changes.
// At least one stop code follows the text in the text's words, the last
// word is filled with more, and a word 013 follows.
// So a reader stops at the first stop code and never mistakes the end
// word's leading codes, two spaces, for text, and Am1Includes' typetext
// still finds the word it ends on.
// A stop code typed prints nothing.

#include "fiodec.h"

#define FIO_NONE 0300       // an entry for a character with no code
#define FIO_CASE 0300       // an entry's case bits: 0100 lower, 0200 upper

// Each ASCII character's entry, as runtime/console.am1's __fiotab holds it,
// the case bits, then the 6-bit code.
// The codes are the emulator's ASCII-to-concise converters', except that
// newline (012) is the carriage return 077 and return (015) has no code.
static const unsigned short gFioTab[128] =
{
    0300, 0300, 0300, 0300, 0300, 0300, 0300, 0300,     // 000
    0075, 0036, 0077, 0300, 0300, 0300, 0300, 0300,     // 010: BS TAB NL
    0300, 0300, 0300, 0300, 0300, 0300, 0300, 0300,     // 020
    0300, 0300, 0300, 0300, 0300, 0300, 0300, 0300,     // 030
    0000, 0205, 0201, 0204, 0300, 0300, 0206, 0202,     // 040: space ! " # $ % & '
    0157, 0155, 0273, 0254, 0133, 0154, 0173, 0121,     // 050: ( ) * + , - . /
    0120, 0101, 0102, 0103, 0104, 0105, 0106, 0107,     // 060: 0-7
    0110, 0111, 0300, 0300, 0207, 0233, 0210, 0221,     // 070: 8 9 : ; < = > ?
    0140, 0261, 0262, 0263, 0264, 0265, 0266, 0267,     // 100: @ A-G
    0270, 0271, 0241, 0242, 0243, 0244, 0245, 0246,     // 110: H-O
    0247, 0250, 0251, 0222, 0223, 0224, 0225, 0226,     // 120: P-W
    0227, 0230, 0231, 0257, 0220, 0255, 0211, 0240,     // 130: X Y Z [ \ ] ^ _
    0156, 0161, 0162, 0163, 0164, 0165, 0166, 0167,     // 140: ` a-g
    0170, 0171, 0141, 0142, 0143, 0144, 0145, 0146,     // 150: h-o
    0147, 0150, 0151, 0122, 0123, 0124, 0125, 0126,     // 160: p-w
    0127, 0130, 0131, 0300, 0256, 0300, 0203, 0300      // 170: x y z { | } ~ DEL
};

// The entry of character c, FIO_NONE above 0177.
static unsigned int fioEntry(unsigned int c)
{
    if( c > 0177 )
    {
        return FIO_NONE;
    }
    return gFioTab[c];
}

// The index of the first character with no FIODEC code, or -1 when every
// one has one.
// '\0' has none.
int fiodecBadChar(const unsigned short *charsP, int len)
{
    int i;

    for( i = 0; i < len; i++ )
    {
        if( (fioEntry(charsP[i]) & FIO_CASE) == FIO_NONE )
        {
            return i;
        }
    }
    return -1;
}

// Add one code to the block being packed, written to wordsP when it is
// not NULL and counted either way.
static void fioPut(unsigned int *wordsP, int *countP, unsigned int code)
{
    int word;

    word = (*countP / 3);
    if( wordsP )
    {
        if( (*countP % 3) == 0 )
        {
            wordsP[word] = 0;
        }
        wordsP[word] = (wordsP[word] | (code << (6 * (2 - (*countP % 3)))));
    }
    (*countP)++;
}

// Pack len characters, every one with a code (fiodecBadChar), as a block,
// into wordsP when it is not NULL.
// Returns the count of words, the end word included.
int fiodecPack(const unsigned short *charsP, int len, unsigned int *wordsP)
{
    unsigned int entry;
    unsigned int caseBits;
    unsigned int current;
    int count;
    int words;
    int i;

    count = 0;
    current = 0;                // unknown, so the first cased one shifts
    for( i = 0; i < len; i++ )
    {
        entry = fioEntry(charsP[i]);
        caseBits = (entry & FIO_CASE);
        if( (caseBits != 0) && (caseBits != current) )
        {
            fioPut(wordsP, &count, ((caseBits == 0100)?FIO_LOWER:FIO_UPPER));
            current = caseBits;
        }
        fioPut(wordsP, &count, (entry & 077));
    }
    do
    {
        fioPut(wordsP, &count, FIO_STOP);
    } while( (count % 3) != 0 );
    words = (count / 3);
    if( wordsP )
    {
        wordsP[words] = FIO_STOP;
    }
    return (words + 1);
}
