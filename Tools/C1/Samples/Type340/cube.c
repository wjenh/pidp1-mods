/*
 * Cube, a wireframe cube tumbling about two axes on the Type 340 display.
 * This is a C version of the am1 FunStuff/Type340Demos/cube.am1 demo.
 *
 * The cube turns 3 times about its vertical axis for every 2 turns about
 * its depth axis, over a cycle of 128 frames.
 * The two rates differ so the motion reads as a tumble, not a spin about
 * some other fixed axis.
 * A fixed 28 degree tilt toward the viewer is applied last.
 * Without it the top and bottom faces would be seen edge on.
 *
 * The am1 version carries its 128 frames as a table computed off-line.
 * This one computes the same table at start-up.
 * The arithmetic is fixed point, with a sine table of one quarter wave.
 * The rotation's entries are fractions scaled by 2^17, multiplied by the
 * PDP-1's mul instruction.
 * The vertex positions are kept with 10 fraction bits, so a sum of three
 * terms still fits a word and no long arithmetic is needed.
 * The rounding matches the off-line table word for word.
 *
 * Each frame is a point and 15 vectors.
 * The vectors walk the cube's 12 edges with 3 edges drawn twice.
 * Every vertex of a cube has three edges, so no single walk can cover them
 * all without repeats.
 * Every vector is a real edge, at most 120 units long after any rotation,
 * so it always fits the 340's limit of 127.
 *
 * Each frame is copied over the vector words of one live display list,
 * which is then run once and waited for.
 *
 * 17-Dec-2026 claude - initial version
 * 17-Dec-2026 claude - start-up made faster, by mul and 10-bit positions in place of long arithmetic
 */
#include <pdp1/type340.h>

#define SCALE 1
#define INTENSITY 6
#define DELAY 1500          // frame pacing, about 45 ms, larger is slower

#define FRAMES 128          // one full cycle, the sine table's period
#define FRAMEWORDS 17       // a Y word, an X word and 15 vectors
#define WALKPOINTS 16
#define NUMV 8
#define H 60                // half the edge length
#define CENTER 512

#define TILTCOS 115729      // cos(28 degrees) as a fraction of 2^17
#define TILTSIN 61534       // sin(28 degrees)
#define POSBITS 10          // a position's fraction bits
#define HPOS (H << POSBITS) // H with them, under 2^17 so a fraction can scale it

// sin(2 pi k / 128) as a fraction, k 0 to 32, a quarter wave.
const int sine[33] = {
         0,   6431,  12847,  19232,  25571,  31848,  38048,  44156,
     50159,  56040,  61786,  67384,  72819,  78079,  83151,  88022,
     92681,  97117, 101319, 105277, 108982, 112423, 115594, 118487,
    121094, 123409, 125427, 127143, 128553, 129652, 130440, 130913,
    131071
    };

// The vertices the walk visits.
// Vertex n has x positive when bit 2 is set, y when bit 1 is, z when bit 0 is.
const int walk[WALKPOINTS] = { 7, 6, 4, 6, 2, 3, 7, 5, 4, 0, 2, 3, 1, 5, 1, 0 };

int frames[FRAMES][FRAMEWORDS];

// Words 1 to 17 take each frame in turn.
int display[FRAMEWORDS + 3] = {
    T340_SCALE(SCALE) | T340_INTENSITY(INTENSITY) | T340_NEXT(T340_POINT),
    [FRAMEWORDS + 1] = T340_HALT,
    T340_HALT
    };

int sinStep(int k);
int frac(int a, int b);
int roundPos(int s);
void buildFrame(int f, int *wordP);

int
main(void)
{
int f;
int i;

    for(f = 0; f < FRAMES; ++f)
    {
        buildFrame(f, frames[f]);
    }

    for(f = 0;; f = ((f + 1) % FRAMES))
    {
        for(i = 0; i < FRAMEWORDS; ++i)
        {
            display[i + 1] = frames[f][i];
        }

        t340_start(display);
        while( (t340_flags() & T340_STOPPED) == 0 )
        {
        }

        for(i = 0; i < DELAY; ++i)
        {
        }
    }
}

// Returns sin(2 pi k / 128) as a fraction, for any k.
int
sinStep(int k)
{
    k = (k & 127);
    if( k <= 32 )
    {
        return(sine[k]);
    }
    if( k <= 64 )
    {
        return(sine[64 - k]);
    }
    if( k <= 96 )
    {
        return(-sine[k - 64]);
    }
    return(-sine[128 - k]);
}

// Returns a times the fraction b, rounded to the nearest.
// Notes:
// - mul leaves twice the product in AC and IO, so AC is the product
//   shifted right 17 places and IO's top bit is its 1/2 bit.
//   IO is never all ones, since twice the product is even.
// - The magnitudes are multiplied, so the rounding is the same either
//   side of zero, and a zero is never negated, which would make it -0.
int
frac(int a, int b)
{
int neg;
int hi;
int lo;

    neg = ((a < 0) != (b < 0));
    if( a < 0 )
    {
        a = -a;
    }
    if( b < 0 )
    {
        b = -b;
    }

    __asm("lac %a; mul %b; dac %hi; dio %lo");
    if( lo < 0 )
    {
        hi++;
    }
    return((neg && (hi != 0))?-hi:hi);
}

// Returns a position with POSBITS fraction bits rounded to whole units.
int
roundPos(int s)
{
int m;

    m = ((((s < 0)?-s:s) + (1 << (POSBITS - 1))) >> POSBITS);
    return(((s < 0) && (m != 0))?-m:m);
}

// Writes frame f's 17 display words at wordP.
// Notes:
// - The rotation is tilt * yaw * roll.
//   Only its top two rows are needed, the screen's x and y.
// - A vertex is a sum of the rows' three terms, each with a sign.
// - The vectors are differences of screen positions, which are positive.
//   A difference of two equal positive words is +0, where a -0 would set
//   every bit of T340_DX's magnitude.
void
buildFrame(int f, int *wordP)
{
int ca, sa, cb, sb;
int termX[3];
int termY[3];
int sx, sy;
int x[NUMV];
int y[NUMV];
int i, k, v;

    // Yaw turns 3 steps a frame, roll 2.
    sa = sinStep(3 * f);
    ca = sinStep((3 * f) + 32);
    sb = sinStep(2 * f);
    cb = sinStep((2 * f) + 32);

    // The rows times H, as positions.
    termX[0] = frac(HPOS, frac(ca, cb));
    termX[1] = frac(HPOS, -frac(ca, sb));
    termX[2] = frac(HPOS, sa);
    termY[0] = frac(HPOS, (frac(TILTCOS, sb) + frac(TILTSIN, frac(sa, cb))));
    termY[1] = frac(HPOS, (frac(TILTCOS, cb) - frac(TILTSIN, frac(sa, sb))));
    termY[2] = frac(HPOS, -frac(TILTSIN, ca));

    for(v = 0; v < NUMV; ++v)
    {
        sx = 0;
        sy = 0;
        for(k = 0; k < 3; ++k)
        {
            // Bit 2 is x, bit 0 is z.
            if( (v & (4 >> k)) != 0 )
            {
                sx += termX[k];
                sy += termY[k];
            }
            else
            {
                sx -= termX[k];
                sy -= termY[k];
            }
        }
        x[v] = (CENTER + roundPos(sx));
        y[v] = (CENTER + roundPos(sy));
    }

    wordP[0] = (T340_Y(y[walk[0]]) | T340_NEXT(T340_POINT));
    wordP[1] = (T340_X(x[walk[0]]) | T340_SHOW | T340_NEXT(T340_VECTOR));
    for(i = 1; i < WALKPOINTS; ++i)
    {
        wordP[i + 1] = (T340_DX(x[walk[i]] - x[walk[i - 1]]) | T340_DY(y[walk[i]] - y[walk[i - 1]]) | T340_VISIBLE);
    }
    wordP[FRAMEWORDS - 1] = (wordP[FRAMEWORDS - 1] | T340_END);
}
