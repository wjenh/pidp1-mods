// The Type 30 display, __dpy and __dpyi, and the speed at which it is drawn.

#include <errno.h>
#include <stdbool.h>
#include <time.h>

#include <pdp1/host.h>

#include "display.h"
#include "hostDisplay.h"

#define POINT_TIME (50 * USEC)      // a dpy with its wait
#define SLEEP_MIN (1000 * USEC)     // a shorter sleep is not reliable
#define LAG_MAX (5000 * USEC)       // how late the deadline can be and still be made up

#define SECOND ((uint64_t)1000000000)

#define CENTER 512

extern int cvtDpyTo1024(int dpy);   // the emulator's IOTs/Lib/display.c

// The emulator's starts here too, at level 0 of the dpy instruction.
static Beam beam = { CENTER, CENTER, type30Intensity(0) };

static void drawPoint(int x, int y, int level);

// Draws a point and waits for it.
// Returns 1 if the light pen saw it, 0 if not.
int
pdp1_dpy(int x, int y, int level)
{
bool hit;

    drawPoint(x, y, level);
    hit = checkLightpen(SCREEN, beam.x, beam.y);
    paceType30(POINT_TIME);
    return(hit);
}

// Draws a point.
void
pdp1_dpyi(int x, int y, int level)
{
    drawPoint(x, y, level);
    paceType30(POINT_TIME);
}

// Sends a point to t30dpy, if it is connected.
// The level is t30dpy's intensity as it stands.
// c1 inverts its top bit for the dpy instruction, and the Type 30 IOT inverts it back.
static void
drawPoint(int x, int y, int level)
{
    ensureOpen();
    beam.x = toScreen(x);
    beam.y = toScreen(y);
    beam.intensity = (level & 07);
    display(SCREEN, beam.x, beam.y, beam.intensity);
}

// Returns the one Type 30's beam.
Beam *
type30Beam(void)
{
    return(&beam);
}

// Returns a Type 30 coordinate as a screen one, 0 to 1023.
// The low 10 bits of a PDP-1 word are in one's complement, so -1 is 01776.
int
toScreen(int coordinate)
{
    if( coordinate < 0 )
    {
        --coordinate;
    }

    return( cvtDpyTo1024(coordinate & 01777) );
}

// Charges the Type 30 for ns of its time, and sleeps if it is ahead.
// Notes:
// - Points sent too fast would wait in the socket, and the picture would fall behind the pen.
// - A sleep ends late, so the deadline runs on from where it was and the next points make it up.
// - Time the program spends not drawing is not made up beyond LAG_MAX.
void
paceType30(uint64_t ns)
{
static uint64_t deadline;
struct timespec when;
uint64_t now;

    clock_gettime(CLOCK_MONOTONIC, &when);
    now = ((uint64_t)when.tv_sec * SECOND) + (uint64_t)when.tv_nsec;
    if( (deadline + LAG_MAX) < now )
    {
        deadline = now;
    }

    deadline += ns;
    if( deadline < (now + SLEEP_MIN) )
    {
        return;
    }

    when.tv_sec = (time_t)(deadline / SECOND);
    when.tv_nsec = (long)(deadline % SECOND);
    while( clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &when, NULL) == EINTR )
    {
    }
}
