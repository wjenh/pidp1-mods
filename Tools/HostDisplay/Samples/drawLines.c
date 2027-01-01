// This is a C version of the am1 assembler drawLines.am1 demo.

#include <stdio.h>
#include <stdbool.h>
#include <pdp1/type30.h>
#include <pdp1/lightpen.h>
#include <type30/type30utils.h>
#ifndef __PDP1__
#include <pdp1/host.h>
#endif

#define TEXTSIZE 2
#define BRIGHTNESS 3
#define MSGX -500
#define MSGY -450
#define MSG2X 350
#define MSG2Y -450

#define MAXPOINTS 1024

int curX, curY;               // the current location, updated as it changes
int pointCount;                 // how many points we have
int xPoints[MAXPOINTS];         // 2 words per point, the x and y coordinates
int yPoints[MAXPOINTS];

void getPoints();
void displayPoints();

int
main(int argc, char **argv)
{
    while(true)
    {
        trackingParameters(PEN_APERTURE300, 25);
        findPen(&curX, &curY);
        getPoints();
        displayPoints();
    }
}

void
getPoints()
{
int tmpX, tmpY;

    pointCount = 0;
    tmpX = curX;
    tmpY = curY;
    trackingParameters(PEN_APERTURE300, 16);

    for(;;)
    {
        // See if we should draw now
        pen_aperture(PEN_APERTURE300);
        t33_format(T33_SIZE(TEXTSIZE) | T33_AUTOSPACE); 
        t33_at(MSGX, MSGY, BRIGHTNESS);
        if( t33_puts("Draw") )
        {
            return;
        }

        trackPen(&curX, &curY);
        targetCross(curX, curY, BRIGHTNESS);

        if( (tmpX != curX) || (tmpY != curY) )
        {
            tmpX = curX;
            xPoints[pointCount] = curX;
            tmpY = curY;
            yPoints[pointCount++] = curY;

            if( pointCount >= MAXPOINTS )
            {
                return;             // that's all we will take
            }
        }
    }
}

void
displayPoints()
{
int i, j;

    t33_format(T33_SIZE(TEXTSIZE) | T33_AUTOSPACE); 
    pen_aperture(PEN_APERTURE300);

    for(i = 0;;)
    {
        // See if we go back to capture
        t33_at(MSG2X, MSG2Y, BRIGHTNESS);
        if( t33_puts("Done") )
        {
            return;
        }

        for( j = 0; j < 100; ++j )
        {
            __dpy(xPoints[i], yPoints[i], 7);
            if( ++i >= pointCount )
            {
                i = 0;
            }
        }
    }
}
