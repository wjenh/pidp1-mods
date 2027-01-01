/*
 * Bounce, a ball bouncing under gravity on the Type 340 display.
 * This is a C version of the am1 FunStuff/Type340Demos/bounce.am1 demo.
 *
 * Each chain of bounces starts at a random point on the top or the left edge.
 * The ball drifts right at a constant speed and falls under constant gravity.
 * Each floor bounce reflects its fall and keeps 3/4 of its speed.
 * A chain ends when the bounces die down or the ball leaves the right edge.
 *
 * On the pidp-1, the low 8 test switches set gravity in raster units per frame squared.
 * All down gives the built-in value.
 * They are read at the start of each chain, so a change shows on the next one.
 * There are no switches if running as a Linux program.
 *
 * The display list is fixed except for the ball's point words.
 * Each frame patches those two words, runs the list once, and waits for its halt.
 *
 */
#include <pdp1/type340.h>
#ifdef __PDP1__
#include <pdp1/switches.h>
#else
#include <unistd.h>
#include <pdp1/host.h>
#define getTestSwitches() 0     // a host program has no switches
#define FRAMEDELAY 6000         // microseconds
#endif

#define SEED 26317          // any nonzero value starts the generator
#define GRAVITY 2           // with the switches all down
#define LAUNCHVX 5          // the drift to the right, raster units per frame
#define BALLRADIUS 8        // the boundary below is drawn for this radius
#define FLOORY 20           // where the floor line is drawn
#define RESTY (FLOORY + BALLRADIUS)     // the ball's center when it touches the floor
#define TOPSTARTY 980
#define LEFTSTARTX 20
#define RIGHTLIMIT 1000
#define MINBOUNCE 4         // a bounce slower than this ends the chain
#define DELAY 400           // frame pacing, about 6 ms, larger is slower

#define BALLSCALE 1
#define BALLINTENSITY 6
#define FLOORINTENSITY 2

// One increment mode word, four steps of one raster unit each.
#define U T340_INCUP
#define D T340_INCDOWN
#define L T340_INCLEFT
#define R T340_INCRIGHT
#define STEPS(a, b, c, d) (T340_SET1(a) | T340_SET2(b) | T340_SET3(c) | T340_SET4(d))

int ballX;
int ballY;
int velX;
int velY;
int gravity;
int rndVal = SEED;

// Words 1 and 2 are the ball's center, patched every frame.
// The ball is a radius 8 circle traced in increment mode.
// An invisible walk goes from the center to its rightmost point,
// then 64 visible steps go once around.
// The steps sample the true circle densely and keep each change of grid point,
// so no long run of one diagonal shows as a flat facet.
int display[] = {
    T340_SCALE(BALLSCALE) | T340_INTENSITY(BALLINTENSITY) | T340_NEXT(T340_POINT),
    T340_Y(500) | T340_NEXT(T340_POINT),
    T340_X(500) | T340_SHOW | T340_NEXT(T340_INCREMENT),
    STEPS(R, R, R, R),
    STEPS(R, R, R, R),
    T340_VISIBLE | STEPS(U, U, U, L),
    T340_VISIBLE | STEPS(U, U, L, U),
    T340_VISIBLE | STEPS(L, U, L, L),
    T340_VISIBLE | STEPS(U, L, L, L),
    T340_VISIBLE | STEPS(L, L, L, D),
    T340_VISIBLE | STEPS(L, L, D, L),
    T340_VISIBLE | STEPS(D, L, D, D),
    T340_VISIBLE | STEPS(L, D, D, D),
    T340_VISIBLE | STEPS(D, D, D, R),
    T340_VISIBLE | STEPS(D, D, R, D),
    T340_VISIBLE | STEPS(R, D, R, R),
    T340_VISIBLE | STEPS(D, R, R, R),
    T340_VISIBLE | STEPS(R, R, R, U),
    T340_VISIBLE | STEPS(R, R, U, R),
    T340_VISIBLE | STEPS(U, R, U, U),
    T340_VISIBLE | STEPS(R, U, U, U),
    T340_END,

    // The floor, a vcontinue vector run to the right edge.
    T340_SCALE(1) | T340_INTENSITY(FLOORINTENSITY) | T340_NEXT(T340_POINT),
    T340_Y(FLOORY) | T340_NEXT(T340_POINT),
    T340_X(0) | T340_SHOW | T340_NEXT(T340_VCONTINUE),
    T340_VISIBLE | T340_RIGHT | T340_DELTAX(1),
    T340_HALT,
    T340_HALT
    };

int nextRandom(void);
void newChain(void);
int moveBall(void);
void showFrame(void);

int
main(void)
{
    for(;;)
    {
        newChain();
        while( moveBall() )
        {
            showFrame();
        }
    }
}

// Advances the generator by one shift-and-xor mix and returns its new value.
// Notes:
// - c1's << on an int keeps the sign, as the PDP-1's sal does, so the
//   sequence is the am1 program's, value for value.
int
nextRandom(void)
{
    rndVal = ((rndVal << 5) ^ rndVal);
    rndVal = ((rndVal >> 7) ^ rndVal);
    rndVal = ((rndVal << 3) ^ rndVal);
    return(rndVal);
}

// Reads gravity from the switches and places the ball at a new start point.
void
newChain(void)
{
int r;

    gravity = (getTestSwitches() & 0377);
    if( gravity == 0 )
    {
        gravity = GRAVITY;
    }

    // Bit 0 picks the edge, the next 9 bits the place along it.
    r = nextRandom();
    if( (r & 1) == 0 )
    {
        ballX = (((r >> 2) & 0777) + 150);
        ballY = TOPSTARTY;
    }
    else
    {
        ballY = (((r >> 2) & 0777) + 200);
        ballX = LEFTSTARTX;
    }

    velX = LAUNCHVX;
    velY = 0;
}

// Moves the ball one frame and bounces it off the floor.
// Returns 1 while the chain goes on, 0 when it has ended.
int
moveBall(void)
{
    velY -= gravity;
    ballX += velX;
    ballY += velY;

    if( ballY < RESTY )
    {
        // The ball rests on the floor line, not through it.
        ballY = RESTY;
        velY = -velY;
        velY -= (velY >> 2);

        if( velY < MINBOUNCE )
        {
            return(0);
        }
    }

    return(ballX < RIGHTLIMIT);
}

// Patches the ball into the list, runs the list once, and paces the frame.
void
showFrame(void)
{
#ifdef __PDP1__
int i;
#endif

    display[1] = (T340_Y(ballY) | T340_NEXT(T340_POINT));
    display[2] = (T340_X(ballX) | T340_SHOW | T340_NEXT(T340_INCREMENT));

    // The floor's vcontinue sets an edge flag before the halt, so wait for the stop itself.
    t340_start(display);
    while( (t340_flags() & T340_STOPPED) == 0 )
    {
    }

#ifdef __PDP1__
    for(i = 0; i < DELAY; ++i)
    {
    }
#else
    usleep(FRAMEDELAY);
#endif
}
