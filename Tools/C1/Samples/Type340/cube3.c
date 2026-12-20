/*
 * Cube3, a wireframe cube turned by dragging a light pen target on the
 * Type 340 display.
 * This is a C version of the am1 FunStuff/Type340Demos/cube3.am1 demo.
 *
 * Every vertex is computed live from a 3 by 3 rotation matrix, nothing
 * is precomputed.
 * The matrix entries are fractions scaled by 2^17, multiplied by the
 * PDP-1's mul instruction.
 * Each drag step turns the matrix by a small yaw and pitch, using the
 * small angle approximations sin(a) = a and cos(a) = 1.
 * That update stretches the matrix very slightly each time.
 * Every fourth step it is made orthonormal again: rows 0 and 1 are pushed
 * apart by half their dot product, row 2 becomes their cross product,
 * and each row is rescaled by 1/sqrt(x) = (3 - x) / 2, which needs no
 * divide.
 *
 * The 340 runs its list in a loop by itself, the cube's 12 edges, the
 * target and a prompt.
 * A pen hit on the target stops the 340 and causes a sequence break.
 * The break handler moves the target to the hit and resumes the 340.
 * The resume leaves the pen off until the target's next lpon, so the
 * target is hit at most once a refresh.
 * The main loop turns each new hit into a rotation and patches the edges
 * into the running list.
 * The pen's motion prediction is done by the display itself.
 *
 * 17-Dec-2026 claude - initial version
 */
#include <pdp1/type340.h>
#include <pdp1/lightpen.h>
#include <pdp1/sbs.h>

#pragma interrupt(penBreak)

// SCALE 1 doubles the cube, there is no room for more.
// SCALE 0 draws and tracks faster.
#define SCALE 0
#define H 60                // half the edge length
#define CUBEINTENSITY 5
#define CENTERX (150 * (SCALE + 1))
#define EXTENTX (CENTERX + (120 * (SCALE + 1)))     // the cube's right side with a margin
#define CENTERY 512
#define MAXSTEP 32          // the largest drag step taken at once

#define NUMV 8
#define NUME 12

// The target and the box it may be dragged in, clear of the cube's
// largest possible extent and of the screen's right edge.
#define APERTURE PEN_APERTURE250
#define TARGETSCALE 1
#define TARGETINTENSITY 5
#define TARGETARM 10
#define TARGETSPAN (TARGETARM * (2 << (TARGETSCALE * 2)))
#define TARGETBOXSIZE (1000 - (EXTENTX + 20))
#define TARGETX (EXTENTX + (TARGETBOXSIZE / 2))
#define TARGETY CENTERY
#define TARGETXMIN (TARGETX - (TARGETBOXSIZE / 2) + (TARGETSPAN / 2))
#define TARGETXMAX (TARGETX + (TARGETBOXSIZE / 2) - (TARGETSPAN / 2))
#define TARGETYMIN (TARGETY - (TARGETBOXSIZE / 2) + (TARGETSPAN / 2))
#define TARGETYMAX (TARGETY + (TARGETBOXSIZE / 2) - (TARGETSPAN / 2))

#define MSGX 100
#define MSGY 100

#define IDENTITY 0377777    // 1.0 as a fraction, the largest 17-bit magnitude
#define CLAMPTHRESH 0200000 // 0.5, an entry smaller than this may cross zero
#define RENORM_INTERVAL 4   // steps between renormalizations

// The display list's words.
#define EDGEWORDS (4 * NUME)
#define TGTYWORD (EDGEWORDS + 1)
#define TGTXWORD (EDGEWORDS + 2)
#define CUBEPARAM (T340_SCALE(SCALE) | T340_INTENSITY(CUBEINTENSITY) | T340_NEXT(T340_POINT))

// The matrix, rows by columns, and the step count for renormalize.
int m[3][3];
int renormCount;

// The vertices, the cube's corners at plus or minus H on each axis.
// Vertices 0 to 3 go round the bottom face, 4 to 7 the top, each above the one 4 less.
const int model[NUMV][3] = {
    { -H, -H, -H }, { H, -H, -H }, { H, H, -H }, { -H, H, -H },
    { -H, -H, H }, { H, -H, H }, { H, H, H }, { -H, H, H }
    };

// Each edge's two vertices.
const int edges[NUME][2] = {
    { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 },
    { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 },
    { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 }
    };

int screenX[NUMV];
int screenY[NUMV];

// The last hit, written by the break handler.
volatile int hitX;
volatile int hitY;
volatile int sawHit;

// Each edge is a parameter word, then Y, X and one vector, patched by buildEdges.
// The target follows, then the prompt, then a jump back to the start,
// so the 340 refreshes the picture by itself.
int display[] = {
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,
    CUBEPARAM, 0, 0, 0,

    T340_SCALE(TARGETSCALE) | T340_INTENSITY(TARGETINTENSITY) | T340_LPON | T340_NEXT(T340_POINT),
    T340_Y(TARGETY) | T340_NEXT(T340_POINT),
    T340_X(TARGETX) | T340_NEXT(T340_PARAMETER),
    T340_TARGET(TARGETARM, TARGETSCALE, TARGETINTENSITY),

    T340_NEXT(T340_POINT) | T340_CHARSETS(2) | T340_SCALE(1) | T340_INTENSITY(5) | T340_LPOFF,
    T340_Y(MSGY) | T340_NEXT(T340_POINT),
    T340_X(MSGX) | T340_NEXT(T340_CHARACTER),
    __type340("Drag the target with the lightpen."),
    T340_NEXT(T340_SUBROUTINE),
    T340_JUMP,              // its address is set at start-up
    T340_HALT
    };

int fmul(int a, int b);
int clampFrac(int newValue, int oldValue);
int clampStep(int d);
int clampRange(int v, int lo, int hi);
void updateMatrix(int dx, int dy);
void rescaleRow(int *rowP, int *outP);
void renormalize(void);
void transformVerts(void);
void buildEdges(void);

int
main(void)
{
int i, j;
int haveLast;
int newX, newY;
int prevX, prevY;

    for(i = 0; i < 3; ++i)
    {
        for(j = 0; j < 3; ++j)
        {
            m[i][j] = ((i == j)?IDENTITY:0);
        }
    }
    renormCount = 0;
    sawHit = 0;
    haveLast = 0;
    prevX = 0;
    prevY = 0;

    display[(sizeof(display) / sizeof(int)) - 2] = (T340_JUMP | T340_NEXT(T340_PARAMETER) | (int)display);
    pen_aperture(APERTURE);

    // Two made-up drag steps give a starting view that is not face on.
    updateMatrix(10, 7);
    renormalize();
    updateMatrix(-6, 9);
    renormalize();
    transformVerts();
    buildEdges();

    t340_start(display);
    sbs_on();

    for(;;)
    {
        while( sawHit == 0 )
        {
        }

        // The handler may break in between the two coordinates.
        sbs_off();
        sawHit = 0;
        newX = hitX;
        newY = hitY;
        sbs_on();

        // The first hit only sets where the drag starts.
        if( haveLast )
        {
            updateMatrix(clampStep(newX - prevX), clampStep(newY - prevY));
            renormalize();
            transformVerts();
            buildEdges();
        }
        haveLast = 1;
        prevX = newX;
        prevY = newY;
    }
}

// Moves the target to a pen hit and resumes the 340.
// Notes:
// - Restarting the 340 at the target instead of resuming would loop on
//   the target while the pen rests on it, and the cube would never be drawn.
void
penBreak(void)
{
int x, y;

    if( t340_pen(&x, &y) )
    {
        hitX = x;
        hitY = y;
        display[TGTXWORD] = (T340_X(clampRange(x, TARGETXMIN, TARGETXMAX)) | T340_NEXT(T340_PARAMETER));
        display[TGTYWORD] = (T340_Y(clampRange(y, TARGETYMIN, TARGETYMAX)) | T340_NEXT(T340_POINT));
        sawHit = 1;
        t340_resume();
    }
}

// Returns the product of two fractions, truncated toward zero.
// Notes:
// - mul leaves the product of the magnitudes, with the sign, in AC and IO,
//   so AC alone is the product shifted right 17 places.
int
fmul(int a, int b)
{
int r;

    __asm("lac %a; mul %b; dac %r");
    return(r);
}

// Returns newValue, unless it has wrapped past plus or minus 1.0.
// Then it returns IDENTITY with oldValue's sign.
// Notes:
// - Only an entry that was already at least 0.5 can wrap in one step.
//   A smaller one changing sign is an ordinary crossing of zero.
int
clampFrac(int newValue, int oldValue)
{
    if( ((newValue < 0) != (oldValue < 0)) && (((oldValue < 0)?-oldValue:oldValue) >= CLAMPTHRESH) )
    {
        return((oldValue < 0)?-IDENTITY:IDENTITY);
    }
    return(newValue);
}

// Returns a drag step limited to plus or minus MAXSTEP.
int
clampStep(int d)
{
    return(clampRange(d, -MAXSTEP, MAXSTEP));
}

// Returns v limited to lo through hi.
int
clampRange(int v, int lo, int hi)
{
    if( v > hi )
    {
        return(hi);
    }
    if( v < lo )
    {
        return(lo);
    }
    return(v);
}

// Turns the matrix by a drag step, M = D * M with D the small angle rotation.
// The shifts set how far a step of one raster unit turns the cube.
void
updateMatrix(int dx, int dy)
{
int o[3][3];
int yaw, pitch;
int i, j;

    yaw = (dx << 9);
    pitch = (dy << 9);

    for(i = 0; i < 3; ++i)
    {
        for(j = 0; j < 3; ++j)
        {
            o[i][j] = m[i][j];
        }
    }

    for(j = 0; j < 3; ++j)
    {
        m[0][j] = clampFrac((o[0][j] + fmul(yaw, o[2][j])), o[0][j]);
        m[1][j] = clampFrac((o[1][j] + fmul(-pitch, o[2][j])), o[1][j]);
        m[2][j] = clampFrac((o[2][j] + fmul(-yaw, o[0][j]) + fmul(pitch, o[1][j])), o[2][j]);
    }
}

// Writes rowP rescaled toward unit length to outP.
// Notes:
// - The squares are halved so their sum, x / 2, is a fraction for x up
//   to 2, and the correction (1 - x) / 2 is smooth for rows too long or
//   too short.
// - A sum past 1.0 only comes from a row far off.
//   It is taken as 1.0, a strong shrink, without forming it, since a
//   signed add that overflows is not defined in C.
void
rescaleRow(int *rowP, int *outP)
{
int sum;
int sq;
int half;
int j;

    sum = 0;
    for(j = 0; j < 3; ++j)
    {
        sq = (fmul(rowP[j], rowP[j]) >> 1);
        if( sq > (IDENTITY - sum) )
        {
            sum = IDENTITY;
        }
        else
        {
            sum = (sum + sq);
        }
    }

    half = ((IDENTITY >> 1) - sum);
    for(j = 0; j < 3; ++j)
    {
        outP[j] = clampFrac((rowP[j] + fmul(rowP[j], half)), rowP[j]);
    }
}

// Makes the matrix orthonormal again, every RENORM_INTERVAL calls.
// Notes:
// - Run on every step, the corrections show as the cube changing shape
//   while it turns.
void
renormalize(void)
{
int t[3][3];
int half;
int i, j;

    if( ++renormCount != RENORM_INTERVAL )
    {
        return;
    }
    renormCount = 0;

    // Rows 0 and 1 each lose half of the other's component.
    half = ((fmul(m[0][0], m[1][0]) + fmul(m[0][1], m[1][1]) + fmul(m[0][2], m[1][2])) >> 1);
    for(j = 0; j < 3; ++j)
    {
        t[0][j] = clampFrac((m[0][j] - fmul(half, m[1][j])), m[0][j]);
        t[1][j] = clampFrac((m[1][j] - fmul(half, m[0][j])), m[1][j]);
    }

    // Row 2 is their cross product, orthogonal to both.
    t[2][0] = clampFrac((fmul(t[0][1], t[1][2]) - fmul(t[0][2], t[1][1])), m[2][0]);
    t[2][1] = clampFrac((fmul(t[0][2], t[1][0]) - fmul(t[0][0], t[1][2])), m[2][1]);
    t[2][2] = clampFrac((fmul(t[0][0], t[1][1]) - fmul(t[0][1], t[1][0])), m[2][2]);

    for(i = 0; i < 3; ++i)
    {
        rescaleRow(t[i], m[i]);
    }
}

// Computes every vertex's screen position, an orthographic projection.
// Notes:
// - A coordinate is shifted up 10 places before its product, so the
//   product keeps 10 fraction bits, and down 10 after the sum.
// - The position is absolute, which the 340 does not scale, so it is
//   scaled here to match the edges' vectors.
void
transformVerts(void)
{
int v;
int px, py, pz;

    for(v = 0; v < NUMV; ++v)
    {
        px = (model[v][0] << 10);
        py = (model[v][1] << 10);
        pz = (model[v][2] << 10);
        screenX[v] = ((((fmul(px, m[0][0]) + fmul(py, m[0][1]) + fmul(pz, m[0][2])) >> 10) << SCALE) + CENTERX);
        screenY[v] = ((((fmul(px, m[1][0]) + fmul(py, m[1][1]) + fmul(pz, m[1][2])) >> 10) << SCALE) + CENTERY);
    }
}

// Patches each edge's Y, X and vector words into the running list.
// Notes:
// - The vector's length is unscaled here, since the 340 scales it.
// - The positions are unscaled before the difference, not after.
//   A negative difference shifted right can become -0, which T340_DX
//   takes as positive with every magnitude bit set.
void
buildEdges(void)
{
int e;
int from, to;
int dx, dy;
int *wordP;

    for(e = 0; e < NUME; ++e)
    {
        from = edges[e][0];
        to = edges[e][1];
        dx = ((screenX[to] >> SCALE) - (screenX[from] >> SCALE));
        dy = ((screenY[to] >> SCALE) - (screenY[from] >> SCALE));

        wordP = &display[(4 * e) + 1];
        wordP[0] = (T340_Y(screenY[from]) | T340_NEXT(T340_POINT));
        wordP[1] = (T340_X(screenX[from]) | T340_NEXT(T340_VECTOR));
        wordP[2] = (T340_DX(dx) | T340_DY(dy) | T340_VISIBLE | T340_END);
    }
}
