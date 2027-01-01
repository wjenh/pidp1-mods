// The Type 33 symbol generator, the t33_ functions of <pdp1/type30.h>.

#include <stdbool.h>

#include <pdp1/type30.h>

#include "display.h"
#include "hostDisplay.h"

#define ROWS 7
#define DOTS 35                     // five columns of ROWS
#define SUBSCRIPT_DROP 2            // how far a subscript is lowered, in dot pitches

#define WORD_MASK 0777777

// The times are from DEC's Type 33 manual, 1964, Table 3-7.
#define DARK_TIME (2 * USEC)        // a dot position with no dot, one timing cycle
#define DOT_TIME (5 * USEC)         // and with one
#define INCREMENT_TIME (2 * USEC)   // each cycle that moves on to the next character
#define INCREMENTS 4                // those cycles at size 0, one more for each size up

#define FIRST_CHAR 040
#define LAST_CHAR 0177

typedef struct
{
    unsigned int left;
    unsigned int right;
} Glyph;

typedef struct
{
    int size;                       // 0 to 3
    bool autoSpace;
} Format;

// glyphs.h is made from the table am1 programs use, in order from FIRST_CHAR.
static const Glyph glyphs[(LAST_CHAR - FIRST_CHAR) + 1] =
{
#include "glyphs.h"
};

static Format current = { 0, false };

static bool drawGlyph(const Format *formatP, unsigned int left, unsigned int right);
static bool drawChar(int c);
static void moveOn(const Format *formatP);

// Sets the size of the characters, and whether there is a gap after each.
void
t33_format(int format)
{
    current.size = T33_SIZE(format);
    current.autoSpace = ((format & T33_AUTOSPACE) != 0);
}

// Sets the next character's lower left corner and level.
// The level goes into the sdb instruction as it is, and the Type 30 IOT inverts its top bit.
// c1 inverts __dpy's before that, so a __dpy of the same level has another intensity.
void
t33_at(int x, int y, int level)
{
Beam *beamP;

    beamP = type30Beam();
    beamP->x = toScreen(x);
    beamP->y = toScreen(y);
    beamP->intensity = type30Intensity(level);
}

// Moves one character to the right.
void
t33_space(void)
{
    moveOn(&current);
}

// Draws a character from its two words.
// Returns 1 if the light pen saw it, 0 if not.
int
t33_glyph(unsigned left, unsigned right)
{
    return( drawGlyph(&current, left, right) );
}

// Draws an ASCII character, or nothing if it has no glyph.
// Returns 1 if the light pen saw it, 0 if not.
int
t33_putc(int c)
{
    return( drawChar(c) );
}

// Draws each character of a string.
// Returns 1 if the light pen saw any of them, 0 if not.
int
t33_puts(const char *s)
{
bool hit;

    hit = false;
    while( *s )
    {
        if( drawChar((unsigned char)*s++) )
        {
            hit = true;
        }
    }

    return(hit);
}

// Draws the glyph of a character from FIRST_CHAR to LAST_CHAR, and nothing for any other.
// Returns whether the light pen saw it.
static bool
drawChar(int c)
{
const Glyph *glyphP;

    if( (c < FIRST_CHAR) || (c > LAST_CHAR) )
    {
        return(false);
    }

    glyphP = &(glyphs[c - FIRST_CHAR]);
    return( drawGlyph(&current, glyphP->left, glyphP->right) );
}

// Draws a character at the Type 30's position, and moves on to the next one's.
// Returns whether the light pen saw it.
// Notes:
// - The dots go up each column in turn, the left column first.
// - The left word has the first 17, then the subscript bit, and the right word has the other 18.
// - The pen is tested once, at the next character's lower left corner, as the emulator's Type 33
//   does.
static bool
drawGlyph(const Format *formatP, unsigned int left, unsigned int right)
{
Beam *beamP;
uint64_t dots;
uint64_t time;
int pitch;
int bottom;
int i;
bool hit;

    ensureOpen();
    beamP = type30Beam();
    pitch = T33_DOT(formatP->size);
    bottom = beamP->y;
    if( left & T33_SUBSCRIPT )
    {
        bottom -= (SUBSCRIPT_DROP * pitch);
    }

    dots = ((uint64_t)((left & WORD_MASK) >> 1) << 18) | (right & WORD_MASK);
    time = 0;
    for( i = 0; i < DOTS; ++i )
    {
        if( (dots >> ((DOTS - 1) - i)) & 1 )
        {
            display(SCREEN, (beamP->x + ((i / ROWS) * pitch)), (bottom + ((i % ROWS) * pitch)),
                beamP->intensity);
            time += DOT_TIME;
        }
        else
        {
            time += DARK_TIME;
        }
    }

    moveOn(formatP);
    time += ((INCREMENTS + (uint64_t)formatP->size) * INCREMENT_TIME);
    hit = checkLightpen(SCREEN, beamP->x, beamP->y);
    paceType30(time);
    return(hit);
}

// Moves the Type 30's position one character to the right, and past the gap if there is one.
// Past the right edge it comes back at the left.
static void
moveOn(const Format *formatP)
{
Beam *beamP;

    beamP = type30Beam();
    beamP->x += T33_WIDTH(formatP->size);
    if( formatP->autoSpace )
    {
        beamP->x += T33_GAP(formatP->size);
    }

    beamP->x &= SCREEN_MASK;
}
