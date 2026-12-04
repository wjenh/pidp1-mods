/*
 * This is an implementation of the PDP-1 Type 30 display.
 * It has been moved from inside the emulator, where it really doesn't belong, here.
 *
 * According to DEC's Type 30E manual, a point takes 45 microseconds from the load pulse at TP10 of
 * the dpy's cycle: 35 usecs of deflection setup, then 10 usecs of intensification, then the
 * display-done pulse, which is also when a light pen hit is reported.
 * Nothing happens at 35 usecs that a program can see, so the two are one 45 usec deadline on the
 * device time base (iotPollAt(), iotHandler.h): stolen cycles and mul/div count, and a
 * throttle lag-cap span does not.
 *
 * 17-Jun-2026 wje finally adding a revision hisotry. Fix for the original incorrect code for twe screen mode.
 * 29-Sep-2026 Claude - the unused IDLEDELAY define is gone with the display aging it was for.
 * 04-Oct-2026 Claude - power clear clears the light pen status and drops an owed completion.
 * 9-Nov-2026 wje - lightpen is always enabled now
 * 4-Dec-2026 Claude - an sdb or aperture IOT completes only when it asks to,
 *   a point it drops still gives the completion its dpy needs.
 */

#include <unistd.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>

#include "display.h"
#include "iotHandler.h"
#include "configuration.h"

//#define DOLOGGING
#include "iotLogger.h"
#define LOG_START 0
#define LOG_DPYSHIFT 0
#define LOG_SDB 0
#define LOG_CONFIG 0
#define LOG_APERTURE 0
#define LOG_POLL 0
#define LOG_LIGHTPEN 0

#define MOVEDELAY 35                // deflection setup delay, usecs
#define DRAWDELAY 10                // intensification delay, usecs
#define APERTURE 6                  // the default, 0.050"

static int flagToBits(int f);       // convert flag number to flag bitmask

extern int cvtDpyTo1024(int);       // from Lib/display.c

// The light pen came with 6 different aperture masks ranging from 0.05 to 0.30 inches.
// The setting of penAperture, see readLightpen() below, emulates these by defining the distance from the
// last dpy coordinates to the light pen coordinates such that if the pen coordinates are within
// penAperture pixels it is considered a hit.
// The setting of penAperture is used to compute penRadius2, which is what is actually compared against.
// This simulates a circular aperture.
// THe nonstandard dpy 3000 extension allows changing the aperture.
// IO contains the aperture size in pixels, 6-61.
// Each pixel corresponds to 1/1024th of the display, or 0.009" on the original Type 30 display.
// APERTURE sets the default value.
// The emulator didn't seem to actually implement a second display for this.
//
// Aperture Setting  Size with 0.009" pixels
// 0.05     6        0.054
// 0.10     11       0.111
// 0.15     17       0.153
// 0.20     22       0.198
// 0.25     28       0.252
// 0.30     33       0.297
//
static int penAperture = APERTURE;
static int penRadius2 = (APERTURE/2) * ( APERTURE/2);  // radius squared
static bool dpyShiftEnabled;
static bool sdbEnabled;
static bool needCompletion;         // a dpy asked for a completion when its point is done
static bool pointPending;           // the armed deadline is to draw a point, not only complete
static bool twoscreensEnabled;
static PDP1 *lastPdp1P;             // from the last call that had it, for the power clear; NULL
                                    // if none, and then no light pen status can have been set

static void configure(void);

// Some machines had a variation where the intensity could be set using the
// xx03xx bits. Snowflake uses it.
// Some had a variant where the display origin could be shifted setting the x origin
// to left edge, center, right edge, the y origin to top, center, bottom using the
// xx30x bits.
// The symbol generator added the sdb variant, invisibly move display point using the value
// xx20xx, which conflicts with the origin-shifting.
// The aperture variant, added to support the pseudo-lightpen, uses
// xx34xx.
// This theoretically could conflict with some intensity setting, but no cases of an intensity
// of intensity 4 have been found.
int
iotHandler(PDP1 *pdp1P, int dev, int pulse, int completion)
{
int i;
int curX, curY, intensity;
int delayTime;
bool noWait;

    lastPdp1P = pdp1P;
    noWait = false;
    delayTime = 0;

    // In the original hardware, an IOT instuction caused the associated hardware to be activated twice.
    // Pulse 0 occured early in the 5usec machine cycle to allow a device to do any initialization
    // and setup it needed.
    // Then later in the cycle it was signaled with pulse == 1 to perform the actual operation.
    // Pulse 0 is used here for the same purpose, initialization.
    if( !pulse )
    {
        curX = 0;
        curY = 0;
        intensity = 0;
        lockDisplayData(0);
        setDisplayData(0, curX, curY, intensity);
        unlockDisplayData(0);

        // Be sure it's set to the current value
        setLightpenRadius2(0, penRadius2);
        CKS(pdp1P) &= ~0400000;  // set by the last dpy completion if lp hit
        return(1);
    }
    else if( (MB(pdp1P) & 003777) == 003407 )       // set lightpen aperture
    {
        // The aperture is the diameter in pixels, allow 6 to 63
        // Each pixel corresponds to the original 0.009"
        i = penAperture;                // current value
        penAperture = IO(pdp1P) & 077; 

        if( penAperture < 6 )
        {
            penAperture = 6;
        }

        // We keep a copy in the dpy struct so checkLightpen can find it
        penRadius2 = (penAperture/2) * (penAperture/2);  // radius squared
        setLightpenRadius2(0, penRadius2);

        noWait = true;

        iotCondLog(LOG_APERTURE,"Aperture was %d, now %d, new radius squared %d\n", i,
            penAperture, getLightpenRadius2(0));
    }
    else
    {
        curX = AC(pdp1P) >> 8;
        curY = IO(pdp1P) >> 8;
        intensity = (MB(pdp1P) >> 6) & 7;

        // Emulate the origin shift that was implemented in some systems
        // It conflicts with sdb, the following test is done.
        // It checks to see if i or C is set to distiguish it from a program that's using
        // sdb, will fail if a prog just does a bare dpy with shift and sdb will be assumed.
        if( dpyShiftEnabled && (MB(pdp1P) & 03000) )
        {
            if(MB(pdp1P) & 01000)        // origin at bottom
            {
                curY ^= 01000;
            }

            if(MB(pdp1P) & 02000)        // origin at left
            {
                curX ^= 01000;
            }

            iotCondLog(LOG_DPYSHIFT,"Dpy shift MB(pdp1P) %06o\n", MB(pdp1P));
        }

        lockDisplayData(0);
        setDisplayData(0, curX, curY, intensity);
        unlockDisplayData(0);

        if( sdbEnabled && ((MB(pdp1P) & 017000) == 02000) )  // sdb is a reposition without drawing a dot
        {
            // This is documented as taking 30 usecs because it doesn't
            // need the addtional time to draw the dot.
            // All it does is set the intensity and reposition x,y, does not honor completion.
            // This means code just had to know that 30 usecs had elapsed, there was no way to check.
            // Just complete immediately.
            // Yes, not historically accurate, but neither is using a mouse for a lightpen.
            noWait = true;
            iotCondLog(LOG_SDB,"Sdb MB(pdp1P) %06o, completion %d\n", MB(pdp1P), completion);
        }
        else
        {
            delayTime = MOVEDELAY + DRAWDELAY;
        }
    }

    // An sdb or aperture IOT completes at once when it asks to do so.
    // It drops a point still pending,/ but not the completion that point's dpy needs.
    // The deadline stays armed to give it at the point's time so an IOT that asked
    // for none cannot end a wait early.
    if( noWait )
    {
        pointPending = false;

        if( completion )
        {
            IOCOMPLETE(pdp1P);
        }
    }

    if( delayTime )
    {
        pointPending = true;

        if( completion )
        {
            needCompletion = true;
        }

        iotPollAt(IOT_TIME_DEVICE, (iotTime(IOT_TIME_DEVICE) + USTONS(delayTime)));
    }

    return(1);
}

void
iotStart()
{
    iotCondLog(LOG_START, "IOT 27 started\n");
    configure();
}

void
iotStop()
{
    iotCloseLog();
}

// Called once when the power switch goes off, before iotStop().
// The core has disarmed the deadline so a point not yet shown is dropped,
// along with any pending completion.
// The light pen status, CKS 0400000, is/ cleared.
// The Type 30E manual (1963, pp. 2-1, 2-2) does't indicate the display gets a power clear input,
// only/ the next dpy's clear pulse, but its flip-flops come up at power-on in no known state, and
// clear is the one a program can rely on, as for the Type 33.
// The aperture is the pen's mask 'physical' one and is kept.
// No return value.
void
iotPowerClear(void)
{
    needCompletion = false;
    pointPending = false;

    if( lastPdp1P )
    {
        CKS(lastPdp1P) &= ~0400000;
    }
}

// Actually put out our dots, 45 usecs after the dpy, unless an sdb or aperture IOT dropped the
// point; then only its completion is given.
void
iotDeadline(PDP1 *pdp1P)
{
int curX, curY, intensity;
int realX, realY;

    lastPdp1P = pdp1P;

    if( !pointPending )
    {
        if( needCompletion )
        {
            needCompletion = false;
            IOCOMPLETE(pdp1P);
        }

        return;
    }

    pointPending = false;
    getDisplayData(0, &curX, &curY, &intensity);

    iotCondLog(LOG_POLL, "IOT 7 poll x %d y %d intensity %d\n",
        curX, curY, intensity);

    // Display subsystem uses 0-1023 coords
    realX = cvtDpyTo1024(curX);
    realY = cvtDpyTo1024(curY);

    // This is when the dot is actually sent.
    display(0, realX, realY, type30Intensity(intensity));

    // There was a 2 screen implementation somewhere that used a hack with the intensity
    // to select the second screen.
    // This of course breaks a lot of other stuff, doubtful it even works correctly.
    if( twoscreensEnabled && (intensity & 4) )
    {
        // unclear what's happening here exactly
        // spacewar 4.4 uses only intensity 0/4
        intensity &= 3;
        display(1, realX, realY, type30Intensity(intensity & 03));
    }
    else if( checkLightpen(0, realX, realY) )
    {
        iotCondLog(LOG_LIGHTPEN, "Lightpen hit at x %d y %d\n", curX, curY);
        CKS(pdp1P) |= 0400000;               // cleared by next dpy
        PFLAGS(pdp1P) |= flagToBits(3);
    }

    if( needCompletion )
    {
        needCompletion = false;
        IOCOMPLETE(pdp1P);
    }
}

// Convert a flag number to the bits needes for program flags
int
flagToBits(int bits)
{
    switch(bits & 7)
    {
    case 1:
        return(040);
    case 2:
        return(020);
    case 3:
        return(010);
    case 4:
        return(004);
    case 5:
        return(002);
    case 6:
        return(001);
    case 7:
        return(077);
    }

    return(0);
}

// Get our configurations settings, can be called more than once.
void
configure()
{
ConfigurationP confP;
ConfigurationSettingP settingP;

    iotCondLog(LOG_CONFIG, "IOT 7 checking configuration\n");
    sdbEnabled = dpyShiftEnabled = twoscreensEnabled = false;

    if( (settingP = findConfigurationSetting(getConfiguration(), "sdb")) )
    {
        iotCondLog(LOG_CONFIG, "IOT 7 sdb is enabled\n");
        sdbEnabled = settingP->onOff;
    }

    // sdb takes priority
    if( !sdbEnabled && (settingP = findConfigurationSetting(getConfiguration(), "dpyshift")) )
    {
        iotCondLog(LOG_CONFIG, "IOT 7 dpy shift is enabled\n");
        dpyShiftEnabled = settingP->onOff;
    }

    if( (settingP = findConfigurationSetting(getConfiguration(), "aperture")) )
    {
        penAperture = settingP->ivalue;
        penRadius2 = (penAperture/2) * (penAperture/2);  // radius squared
        iotCondLog(LOG_CONFIG, "IOT 7 aperture %d\n", settingP->ivalue);
    }

    if( (settingP = findConfigurationSetting(getConfiguration(), "twoscreens")) )
    {
        iotCondLog(LOG_CONFIG, "IOT 7 second screen is enabled\n");
        twoscreensEnabled = settingP->onOff;
    }
}
