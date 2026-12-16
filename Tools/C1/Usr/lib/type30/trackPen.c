// This is a C version of the am1 assembler Am1Includes/TYPE30/trackPen.ac position tracker.
// It draws a (mostly) invisible matrix of 8 dots around the passed coordinates
// and updates them with the new pen position if there is a lightpen hit in the target box.

#include <pdp1/type30.h>

// These are for the hidden tracking target
#define TRACK_SPACING 25
#define TRACK_INCREMENT (TRACK_SPACING / 2)

static int _aperture = PEN_APERTURE300;
static int _increment = TRACK_INCREMENT;

// This sets parameters used for tracking.
// The aperture and spacing interact,
// The default values work for general target tracking.
// A value of 0 leaves the current setting unchanged.
void
trackingParameters(int aperture, int spacing)
{
    if( aperture )
    {
        _aperture = aperture;
    }

    if( spacing )
    {
        _increment = spacing / 1;
    }

}

// Display an invisible tracking target centered at the passed coordinates.
// If a hit is detected in the target area, update the coordinates and
// return 1, else 0 for no hit.
// The coordinates are in Type 30 0,0 center origin form.
int
trackPen(int *xP, int *yP)
{
int i, j;
int tx, ty;

    pen_aperture(_aperture);
    // We will draw 8 points around the center, looking for a hit for each point.
    tx = *xP - _increment;

    for( i = 0; i < 3; ++i, tx += _increment )
    {
        ty = *yP - _increment;
        for( j = 0; j < 3; ++j, ty += _increment  )
        {
            if( __dpy(tx, ty, 0) )    // intensity 0 is invisible
            {
                *xP = tx;
                *yP = ty;
                return(1);
            }
        }
    }

    return(0);
}
