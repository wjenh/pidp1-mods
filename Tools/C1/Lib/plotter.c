// plotter.c - <pdp1/plotter.h>, the CalComp plotter.
// Each command waits for the plotter's free flag and starts it without
// the IOT's wait, so the program computes while the pen moves.
// A command given while the plotter is busy would be lost.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <pdp1/plotter.h>

int __c1_iot(int bits, int io);

// The plotter's commands, as Am1Includes' PLOTTER/plotterdefs.ah has them,
// in the device and pulse bits __c1_iot takes.
// Pulses of one group combine by OR.
#define PL_PU 01473         // pen up
#define PL_PR 02173         // pen right
#define PL_DU 02273         // drum up
#define PL_DD 02473         // drum down
#define PL_PL 03173         // pen left
#define PL_UD 03273         // drum up, in pen left's group
#define PL_PD 03473         // pen down
#define PL_NOP 00073        // nothing, but loads the plotter
#define PL_CKS 00033        // cks, the status word in IO
#define PL_FREE 02000       // cks bit 7, the plotter free, by plottercks's default

static int gPlotX;
static int gPlotY;
static int gPlotOn;         // plnop has been given

// Waits until the plotter is free.
// Until the program's first command the flag reads 0 whatever the
// plotter's state, so that command is plnop.
void
plot_wait(void)
{
    if( !gPlotOn )
    {
        gPlotOn = 1;
        __c1_iot(PL_NOP, 0);
    }
    while( !(__c1_iot(PL_CKS, 0) & PL_FREE) )
    {
    }
}

// Starts the command bits once the plotter is free.
static void
plotCmd(int bits)
{
    plot_wait();
    __c1_iot(bits, 0);
}

// Lowers or lifts the pen.
void
plot_pen(int down)
{
    plotCmd( down?PL_PD:PL_PU );
}

// Takes one step by dx's and dy's signs.
void
plot_step(int dx, int dy)
{
int bits;

    if( dx > 0 )
    {
        bits = PL_PR;
        if( dy > 0 )
        {
            bits = (bits | PL_DU);
        }
        else if( dy < 0 )
        {
            bits = (bits | PL_DD);
        }
        gPlotX++;
    }
    else if( dx < 0 )
    {
        bits = PL_PL;
        if( dy > 0 )
        {
            bits = (bits | PL_UD);
        }
        else if( dy < 0 )
        {
            // Pen left and drum down are in different groups, so this takes
            // two steps.
            plotCmd(PL_PL);
            bits = PL_DD;
        }
        gPlotX--;
    }
    else if( dy > 0 )
    {
        bits = PL_DU;
    }
    else if( dy < 0 )
    {
        bits = PL_DD;
    }
    else
    {
        return;
    }
    if( dy > 0 )
    {
        gPlotY++;
    }
    else if( dy < 0 )
    {
        gPlotY--;
    }
    plotCmd(bits);
}

// Draws a straight line of dx, dy steps.
void
plot_move(int dx, int dy)
{
int sx;
int sy;
int ax;
int ay;
int major;
int minor;
int acc;
int k;

    sx = ( (dx > 0)?1:((dx < 0)?-1:0) );
    sy = ( (dy > 0)?1:((dy < 0)?-1:0) );
    ax = ( (dx < 0)?-dx:dx );
    ay = ( (dy < 0)?-dy:dy );
    if( ax >= ay )
    {
        major = ax;
        minor = ay;
    }
    else
    {
        major = ay;
        minor = ax;
    }
    // acc is the shorter axis's travel past its last step, counted in the
    // longer axis's steps and started at half of one, so the staircase is
    // centered on the line.
    // It is tested against major - minor before minor is added, so it
    // never exceeds major.
    acc = (major / 2);
    for( k = 0; k < major; k++ )
    {
        if( acc >= (major - minor) )
        {
            acc -= (major - minor);
            plot_step(sx, sy);
        }
        else
        {
            acc += minor;
            if( ax >= ay )
            {
                plot_step(sx, 0);
            }
            else
            {
                plot_step(0, sy);
            }
        }
    }
}

// Draws a straight line to (x, y).
void
plot_to(int x, int y)
{
    plot_move((x - gPlotX), (y - gPlotY));
}

// Returns the carriage position the library keeps.
int
plot_x(void)
{
    return gPlotX;
}

// Returns the drum position the library keeps.
int
plot_y(void)
{
    return gPlotY;
}
