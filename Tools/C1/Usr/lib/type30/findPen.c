// This is a C version of the am1 assembler LIGHTPEN/findPen.ac lightpen locator.
// It sweeps lines of dots down the screen looking for a lightpen hit.
// When one is seen, it returns the hit coordinates in Type 30 0,0 center-of-screen form.
//
// 22-Dec-2026 claude - the aperture set here, since the header declares no parameter for it.

#include <pdp1/type30.h>
#include <pdp1/lightpen.h>

#define DELTA 8         // pixel spacing for the capture grid
#define FIND_APERTURE PEN_APERTURE200   // works well for finding

// This sets the pen's aperture to FIND_APERTURE.
// On return, *xP and *yP will have been updated.
void
findPen(int *xP, int *yP)
{
int x, y;

    pen_aperture(FIND_APERTURE);

    for(;;)
    {
        for( y = 512 - DELTA; y > -512; y -= DELTA )
        {
            for( x = -512 + DELTA; x < 512; x += DELTA )
            {
                if(  __dpy(x,y,2) )
                {
                    *xP = x;
                    *yP = y;
                    return;                 // where we start
                }
            }
        }
    }
}
