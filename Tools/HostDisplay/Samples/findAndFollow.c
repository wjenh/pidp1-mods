// This is a C version of the am1 assembler findAndFollow.am1 demo.

#include <stdio.h>
#include <stdbool.h>
#include <pdp1/type30.h>
#include <type30/type30utils.h>
#ifndef __PDP1__
#include <pdp1/host.h>
#endif

#define DELTA 8         // pixel spacing for the capture grid
#define TEXTSIZE 1      // for tracking
#define BRIGHTNESS 3
#define MSGX -500       // these specify where the reset message is displayed
#define MSGY -450

// These are for the hidden actual tracking target
#define TRACK_SPACING 25
#define TRACK_INCREMENT (TRACK_SPACING / 2)

void follow(void);
void findPen(int *xP, int *yP);
int trackPen(int *xP, int *yP);

int x, y;               // the current location, updated as it changes

int
main(int argc, char **argv)
{
    while(true)
    {
        findPen(&x, &y);
        follow();
    }
}

void
follow()
{
    // targetCross() displays the visible tracking target,
    // track() is the actual position tracker.
    // checkDone() returns 1 if the reset label was selected, else 0.
    for(;;)
    {
        trackPen(&x, &y);
        targetCross(x, y, BRIGHTNESS);

        // See if we should go back to locating
        t33_at(MSGX, MSGY, 2);
        if( t33_puts("Reset") )
        {
            return;
        }
    }
}
