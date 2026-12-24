// fiodec.c - <pdp1/fiodec.h>, FIODEC blocks, three 6-bit codes a word, the
// first in the top bits, packed from C strings and read back, and written
// to the console.
// A block is laid out as the compiler's fiodec.c lays out a __fiodec
// literal.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.
// 23-Dec-2026 claude - #pragma console(none), under __C1_NO_CONSOLE.

#include <pdp1/console.h>
#include <pdp1/fiodec.h>
#include <stdio.h>

void __c1_tyocode(int code);

#define FIO_NONE 0300       // an entry for a character with no code
#define FIO_CASE 0300       // an entry's case bits, 0100 lower and 0200 upper

#define FW_COUNT 0          // fioWalk's how, to count and copy to dst
#define FW_TTY 1            // each code typed as it is
#define FW_PUNCH 2          // each code punched as it is
#define FW_ASCII 3          // each character to the console as ASCII

// Each ASCII character's entry, the case bits, then the 6-bit code, as the
// run-time's __fiotab holds them.
// Newline is the carriage return 077, and return has no code.
static const unsigned char gFioA2F[128] =
{
    0300, 0300, 0300, 0300, 0300, 0300, 0300, 0300,
    0075, 0036, 0077, 0300, 0300, 0300, 0300, 0300,
    0300, 0300, 0300, 0300, 0300, 0300, 0300, 0300,
    0300, 0300, 0300, 0300, 0300, 0300, 0300, 0300,
    0000, 0205, 0201, 0204, 0300, 0300, 0206, 0202,
    0157, 0155, 0273, 0254, 0133, 0154, 0173, 0121,
    0120, 0101, 0102, 0103, 0104, 0105, 0106, 0107,
    0110, 0111, 0300, 0300, 0207, 0233, 0210, 0221,
    0140, 0261, 0262, 0263, 0264, 0265, 0266, 0267,
    0270, 0271, 0241, 0242, 0243, 0244, 0245, 0246,
    0247, 0250, 0251, 0222, 0223, 0224, 0225, 0226,
    0227, 0230, 0231, 0257, 0220, 0255, 0211, 0240,
    0156, 0161, 0162, 0163, 0164, 0165, 0166, 0167,
    0170, 0171, 0141, 0142, 0143, 0144, 0145, 0146,
    0147, 0150, 0151, 0122, 0123, 0124, 0125, 0126,
    0127, 0130, 0131, 0300, 0256, 0300, 0203, 0300
};

// Each code's ASCII character, lower case for codes 0 to 077, upper case
// 0100 above, as the run-time's __tyitab.
// It is 0 for a code that is no character, such as the shifts, the
// ribbon's colors and codes the typewriter lacks.
static const unsigned char gFioF2A[128] =
{
    ' ', '1', '2', '3', '4', '5', '6', '7',
    '8', '9', 0, 0, 0, 0, 0, 0,
    '0', '/', 's', 't', 'u', 'v', 'w', 'x',
    'y', 'z', 0, ',', 0, 0, '\t', 0,
    '@', 'j', 'k', 'l', 'm', 'n', 'o', 'p',
    'q', 'r', 0, 0, '-', ')', '`', '(',
    0, 'a', 'b', 'c', 'd', 'e', 'f', 'g',
    'h', 'i', 0, '.', 0, '\b', 0, '\n',
    ' ', '"', '\'', '~', '#', '!', '&', '<',
    '>', '^', 0, 0, 0, 0, 0, 0,
    '\\', '?', 'S', 'T', 'U', 'V', 'W', 'X',
    'Y', 'Z', 0, '=', 0, 0, '\t', 0,
    '_', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
    'Q', 'R', 0, 0, '+', ']', '|', '[',
    0, 'A', 'B', 'C', 'D', 'E', 'F', 'G',
    'H', 'I', 0, '*', 0, '\b', 0, '\n'
};

static __word *gFpP;        // fiodec_pack's next word
static __word gFpWord;      // the codes not yet written
static int gFpCodes;        // how many, 0 to 2
static int gFpWords;        // the words the block has so far
static int gFpMax;          // the words dst has

// Adds one code to the block fiodec_pack is making, writing each word that
// fills while dst has room.
// __word's << is logical, so the first code's top bit reaches the word's
// top bit.
static void
fpPut(int code)
{
    gFpWord = ((gFpWord << 6) | code);
    gFpCodes++;
    if( gFpCodes == 3 )
    {
        if( gFpWords < gFpMax )
        {
            gFpP[gFpWords] = gFpWord;
        }
        gFpWords++;
        gFpWord = 0;
        gFpCodes = 0;
    }
}

// Packs src into the block dst of nwords words, dropping characters with no
// code.
// Returns the words written, or -1 when the block does not fit.
int
fiodec_pack(__word *dst, const char *src, int nwords)
{
int entry;
int caseBits;
int current;

    gFpP = dst;
    gFpWord = 0;
    gFpCodes = 0;
    gFpWords = 0;
    gFpMax = nwords;
    current = 0;                // unknown, so the first cased one shifts
    for( ; *src; src++ )
    {
        if( (*src & 0377) > 0177 )
        {
            continue;
        }
        entry = gFioA2F[*src & 0177];
        caseBits = (entry & FIO_CASE);
        if( caseBits == FIO_NONE )
        {
            continue;
        }
        if( (caseBits != 0) && (caseBits != current) )
        {
            fpPut(( caseBits == 0100 )?FIODEC_LOWER:FIODEC_UPPER);
            current = caseBits;
        }
        fpPut(entry & 077);
    }
    do
    {
        fpPut(FIODEC_STOP);
    } while( gFpCodes != 0 );
    if( gFpWords >= nwords )
    {
        return -1;
    }
    dst[gFpWords] = FIODEC_STOP;
    return (gFpWords + 1);
}

// Walks the block src to its first stop code, as how says.
// With FW_COUNT, the characters are copied to dst while fewer than
// size - 1 are there.
// Returns the characters the block holds.
static int
fioWalk(const __word *src, int how, char *dst, int size)
{
__word w;
int count;
int upper;
int code;
int i;
int c;

    count = 0;
    upper = 0;
    for( ; ; src++ )
    {
        w = *src;
        for( i = 0; i < 3; i++ )
        {
            if( i == 0 )
            {
                code = (int)((w >> 12) & 077);
            }
            else if( i == 1 )
            {
                code = (int)((w >> 6) & 077);
            }
            else
            {
                code = (int)(w & 077);
            }
            if( code == FIODEC_STOP )
            {
                return count;
            }
            // Only fiodec_puts writes the console, and c1 refuses it in a
            // program with none, which may still unpack a block.
#ifndef __C1_NO_CONSOLE
            if( how == FW_TTY )
            {
                __c1_tyocode(code);
            }
            else if( how == FW_PUNCH )
            {
                putchar(code);
            }
            else
#endif
            if( code == FIODEC_LOWER )
            {
                upper = 0;
            }
            else if( code == FIODEC_UPPER )
            {
                upper = 0100;
            }
            else if( (c = gFioF2A[code + upper]) != 0 )
            {
#ifndef __C1_NO_CONSOLE
                if( how == FW_ASCII )
                {
                    putchar(c);
                }
                else
#endif
                if( count < (size - 1) )
                {
                    dst[count] = c;
                }
                count++;
            }
        }
    }
}

// Unpacks the block src as a C string in dst, cut to size - 1 characters.
// Returns the characters the block holds, which can be more than dst got.
int
fiodec_unpack(char *dst, const __word *src, int size)
{
int count;

    count = fioWalk(src, FW_COUNT, dst, size);
    if( size > 0 )
    {
        dst[( count < (size - 1) )?count:(size - 1)] = '\0';
    }
    return count;
}

// Returns the characters the block src holds.
int
fiodec_len(const __word *src)
{
    return fioWalk(src, FW_COUNT, NULL, 0);
}

// Writes the block src to the console, as codes on the typewriter and the
// punch, and as ASCII on any other.
void
fiodec_puts(const __word *src)
{
int which;

    which = console_which();
    if( which == CONSOLE_TTY )
    {
        fioWalk(src, FW_TTY, NULL, 0);
    }
    else if( which == CONSOLE_PUNCH )
    {
        fioWalk(src, FW_PUNCH, NULL, 0);
    }
    else
    {
        fioWalk(src, FW_ASCII, NULL, 0);
    }
}
