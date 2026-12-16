// type340.c - t340_text, a string as Type 340 character words, three
// 6-bit codes a word, the first in the top bits.
// The words are packed as am1's type340 directive packs them, by am1's
// asciiToType340 and type340Shift.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <pdp1/type340.h>

#define T3_UPPER 035        // shift to set 1
#define T3_LOWER 036        // shift to set 2
#define T3_END 037          // end, back to parameter mode
#define T3_CR 034           // carriage return, with a line feed
#define T3_BS 072           // backspace, in set 2

static int *gT3P;           // the next word to write
static int gT3Word;         // the codes not yet written, the first's top
                            // bit apart
static int gT3Top;          // the first code's top bit, 040
static int gT3Codes;        // how many, 0 to 2
static int gT3Words;        // the words written

// Adds one code, writing the word when it holds three.
static void
t3Put(int code)
{
    // The word's top bit is the first code's 040, which << cannot shift
    // into the sign, since sal keeps the sign.
    // The bit is kept apart and set by ~0377777, the word with only that
    // bit.
    // c1's | keeps an int's bits as they are.
    if( gT3Codes == 0 )
    {
        gT3Top = code & 040;
        code = code & 037;
    }
    gT3Word = (gT3Word << 6) | code;
    gT3Codes++;
    if( gT3Codes == 3 )
    {
        if( gT3Top )
        {
            gT3Word = gT3Word | ~0377777;
        }
        *gT3P++ = gT3Word;
        gT3Words++;
        gT3Word = 0;
        gT3Codes = 0;
    }
}

// Returns the code of c, or -1 when it has none.
// *shiftP is 1 for set 1, -1 for set 2 and 0 for either.
static int
t3Code(int c, int *shiftP)
{
    *shiftP = 0;
    if( (c >= 'a') && (c <= 'z') )
    {
        *shiftP = -1;
        return c - 'a' + 1;
    }
    if( (c >= '@') && (c <= 'Z') )
    {
        *shiftP = (c == '@')?0:1;
        return c - '@';
    }
    if( (c > ' ') && (c <= '?') )
    {
        *shiftP = 1;
        return c;
    }
    *shiftP = -1;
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
    case '\b':
        return T3_BS;
    }
    *shiftP = 0;
    if( c == ' ' )
    {
        return c;
    }
    if( (c == '\n') || (c == '\r') )
    {
        return T3_CR;
    }
    return -1;
}

// Writes s at list as character words, from a shift to its end code.
// Returns the number of words written.
int
t340_text(int *list, const char *s)
{
const char *p;
int code;
int shift;
int upper;

    gT3P = list;
    gT3Word = 0;
    gT3Codes = 0;
    gT3Words = 0;

    // The first shift is written whatever the 340's state.
    // It is the set of the first character that names one, set 1 when none
    // does.
    upper = 1;
    for( p = s; *p; p++ )
    {
        if( (t3Code(*p, &shift) >= 0) && shift )
        {
            upper = (shift > 0);
            break;
        }
    }
    t3Put(upper?T3_UPPER:T3_LOWER);

    for( p = s; *p; p++ )
    {
        code = t3Code(*p, &shift);
        if( code < 0 )
        {
            continue;
        }
        if( (shift > 0) && !upper )
        {
            t3Put(T3_UPPER);
            upper = 1;
        }
        else if( (shift < 0) && upper )
        {
            t3Put(T3_LOWER);
            upper = 0;
        }
        t3Put(code);
    }
    t3Put(T3_END);
    while( gT3Codes != 0 )
    {
        t3Put(0);
    }
    return gT3Words;
}
