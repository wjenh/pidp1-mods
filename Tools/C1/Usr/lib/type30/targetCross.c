// This draws a cross at the given coordinates.
// It is generally used as a visible tracking target.
// It used the Type 33 symbol generator to create the cross.

#include <pdp1/type30.h>

#define TEXTSIZE 1          // the character size to use, 1 is reasonable

// The values in the cross arrays are OCTAL!
static unsigned int cross1a[] = {
    0004020,
    0004036,
    0004020
};

static unsigned int cross1b[] = {
    0040201,
    0740201,
    0040201
};

static unsigned int cross2[] = {
    0000016,
    0740000
};

// Put up cross at the given location.
// The coordinates are Type 30 0,0 center origin.
// The brightness is as for the Type 33 symbol generator.
void
targetCross(int x, int y, int brightness)
{
int i;

    // The cross is drawn using the Type 33 symbol generator,
    // drawn from 4 glyphs.
    t33_format(T33_SIZE(TEXTSIZE));    // no autospacing
    t33_at(x - (7 * (2 + TEXTSIZE)), y - (6 * (2 + TEXTSIZE)), brightness);
    for( i = 0; i < 3; ++i )
    {
        t33_glyph(cross1a[i], cross1b[i]);
    }
    t33_at(x - (2 * (2 + TEXTSIZE)), y + 2 + TEXTSIZE, 2);
    t33_glyph(cross2[0], cross2[1]);
}
