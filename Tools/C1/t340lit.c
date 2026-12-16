// t340lit.c - the packing of a __type340 literal, Type 340 character codes
// three to a word as am1's type340 directive packs them.
//
// The text is read by am1's rules, not C's.
// Its escapes are am1's, \U \L \A \e \b \s \u \n \l \r, \\, \" and one or
// two octal digits.
// An unknown escape keeps its character, with a warning, as am1 does.
// am1 shifts by itself.
// A lower-case letter or a set 2 character after upper puts a lower shift
// first, and an upper-case letter, a digit or a set 1 character after lower
// puts an upper shift first.
// \U or \L takes the shift over, and \A gives it back.
// am1 starts a text in upper and writes no shift for it.
// t340Pack puts an upper shift first when am1's first code is not a shift,
// so the text shows alike whatever shift the 340 was left in by the text
// before it.
// An end code ends the text unless the text holds one (\e), and the last
// word is filled with code 0.

#include <string.h>

#include "t340lit.h"

#define T340_LF 033         // line feed
#define T340_CR 034         // carriage return, which the 340 takes as both
#define T340_UPPER 035      // the upper shift, set 1
#define T340_LOWER 036      // the lower shift, set 2
#define T340_END 037        // the end of the text, back to parameter mode
#define T340_BKSP 072       // backspace, a lower-set code
#define T340_SUBSCR 073     // subscript, a lower-set code
#define T340_SUPER 077      // superscript, a lower-set code

// What an escape stands for when it is not a code, above the 6-bit codes
// so an octal escape is never taken for one.
#define ESC_PLAIN 0100      // the escaped character itself, as if typed
#define ESC_AUTO 0101       // shifting by the text again
#define ESC_NL 0102         // newline, which is the carriage return
#define ESC_BKSP 0103       // backspace, shifted to lower first
#define ESC_SUBSCR 0104     // subscript, likewise
#define ESC_SUPER 0105      // superscript, likewise

// The words being packed, wordsP NULL when they are only counted.
typedef struct T340Pack
{
    unsigned int *wordsP;
    int count;              // the codes put so far
} T340Pack;

// Adds one code to the words, three a word, the first in the top bits.
static void
packCode(T340Pack *packP, unsigned int code)
{
int word;

    word = (packP->count / 3);
    if( packP->wordsP )
    {
        if( (packP->count % 3) == 0 )
        {
            packP->wordsP[word] = 0;
        }
        packP->wordsP[word] = (packP->wordsP[word] | (code << (6 * (2 - (packP->count % 3)))));
    }
    packP->count++;
}

// Adds one of am1's codes, with the upper shift before the first code when
// that code is not a shift.
static void
packPut(T340Pack *packP, unsigned int code)
{
    if( (packP->count == 0) && (code != T340_UPPER) && (code != T340_LOWER) )
    {
        packCode(packP, T340_UPPER);
    }
    packCode(packP, code);
}

// Returns the shift an ASCII character needs, as am1's type340Shift gives it.
// Returns 1 for upper, -1 for lower and 0 for either.
static int
charShift(unsigned int c)
{
    if( (c == 0) || (c >= 0200) )
    {
        return 0;
    }
    if( (c >= 'a') && (c <= 'z') )
    {
        return -1;
    }
    if( ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) )
    {
        return 1;
    }
    if( strchr("!\"#$%&'()*+,-./:;<=>?", (int)c) )
    {
        return 1;
    }
    if( strchr("~\\[]{}_|`^", (int)c) )
    {
        return -1;
    }
    return 0;
}

// Returns the code of an ASCII character, as am1's asciiToType340 gives it.
// A character the 340 lacks is the blob, code 0.
static unsigned int
charCode(unsigned int c)
{
    if( (c >= 'a') && (c <= 'z') )
    {
        c = ((c - 'a') + 'A');
    }
    if( (c >= '@') && (c <= 'Z') )
    {
        return (c - '@');
    }
    if( (c >= ' ') && (c <= '?') )
    {
        return c;
    }
    switch( c )
    {
    case '~':
        return 043;
    case '\\':
        return 052;
    case '[':
        return 053;
    case ']':
        return 054;
    case '{':
        return 055;
    case '}':
        return 056;
    case '_':
        return 060;
    case '|':
        return 062;
    case '`':
        return 066;
    case '^':
        return 067;
    default:
        return 0;
    }
}

// Returns the code or ESC_ value of the escape at textP[*iP], the character
// after the backslash, and leaves *iP on the escape's last character.
// An unknown escape is warned of at *locP when locP is not NULL.
static unsigned int
escapeCode(const unsigned short *textP, int len, int *iP, const SrcLoc *locP)
{
unsigned int c;
unsigned int number;

    c = textP[*iP];
    switch( c )
    {
    case '\\':
    case '"':
        return ESC_PLAIN;
    case 'e':
        return T340_END;
    case 'U':
        return T340_UPPER;
    case 'L':
        return T340_LOWER;
    case 'A':
        return ESC_AUTO;
    case 'b':
        return ESC_BKSP;
    case 's':
        return ESC_SUPER;
    case 'u':
        return ESC_SUBSCR;
    case 'n':
        return ESC_NL;
    case 'l':
        return T340_LF;
    case 'r':
        return T340_CR;
    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7':
        // One or two digits, as am1 reads them.
        number = (c - '0');
        if( ((*iP + 1) < len) && (textP[*iP + 1] >= '0') && (textP[*iP + 1] <= '7') )
        {
            (*iP)++;
            number = ((number * 8) + (textP[*iP] - '0'));
        }
        return number;
    default:
        if( locP )
        {
            diagWarning(*locP, "\\%c is not a type340 escape, using the %c", (int)c, (int)c);
        }
        return ESC_PLAIN;
    }
}

// Packs a literal's text, as written, into wordsP when it is not NULL.
// Returns the count of words.
// Warns of an unknown escape only when locP is not NULL, for a quiet repack.
int
t340Pack(const unsigned short *textP, int len, unsigned int *wordsP, const SrcLoc *locP)
{
T340Pack pack;
unsigned int c;
unsigned int code;
int upper;
int forced;
int sawEnd;
int shift;
int plain;
int i;

    pack.wordsP = wordsP;
    pack.count = 0;
    upper = 1;
    forced = 0;
    sawEnd = 0;
    for( i = 0; i < len; i++ )
    {
        c = textP[i];
        plain = 1;
        code = 0;
        if( (c == '\\') && ((i + 1) < len) )
        {
            i++;
            c = textP[i];
            code = escapeCode(textP, len, &i, locP);
            plain = (code == ESC_PLAIN);
            if( !plain && ((code == ESC_BKSP) || (code == ESC_SUBSCR) || (code == ESC_SUPER)) )
            {
                // These are lower-set codes, so shifting by the text gets
                // there first.
                if( !forced && upper )
                {
                    upper = 0;
                    packPut(&pack, T340_LOWER);
                }
                code = ( (code == ESC_BKSP)?T340_BKSP:((code == ESC_SUBSCR)?T340_SUBSCR:T340_SUPER) );
            }
            else if( code == T340_UPPER )
            {
                // An octal 35 is a \U too, as in am1.
                upper = 1;
                forced = 1;
            }
            else if( code == T340_LOWER )
            {
                upper = 0;
                forced = 1;
            }
            else if( code == ESC_AUTO )
            {
                forced = 0;
                continue;
            }
            else if( code == ESC_NL )
            {
                code = T340_CR;
            }
            else if( code == T340_END )
            {
                sawEnd = 1;
            }
        }
        if( plain )
        {
            shift = charShift(c);
            if( !forced && (shift > 0) && !upper )
            {
                upper = 1;
                packPut(&pack, T340_UPPER);
            }
            else if( !forced && (shift < 0) && upper )
            {
                upper = 0;
                packPut(&pack, T340_LOWER);
            }
            code = charCode(c);
        }
        packPut(&pack, code);
    }
    if( !sawEnd )
    {
        packPut(&pack, T340_END);
    }
    return ((pack.count + 2) / 3);
}
