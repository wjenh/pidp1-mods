// condition.c - SIGNAL, SIGNAL_STOP and SETUNWIND at run time.
// The compiler gives this file to c1 only if the program has an ENABLE or calls one of those
// three.
// Each active routine with an ENABLE has a frame, and the frames are in a list that begins
// with the most recent one.
// Each signal that is being handled is in a second list.
// A signal from inside a handler uses that list to find how far the earlier signal's search
// had gone.
// BL_CONSOLE is defined if the program uses the console, and only then are there messages.
// Without it a stop is a halt with the condition value in AC.

#include <stdlib.h>
#ifdef BL_CONSOLE
#include <stdio.h>
#endif

#include "condition.h"

#define UNWINDING 014               // SS$UNW
#define SEVERITY 7                  // the severity bits of a condition value
#define SEVERE 4

#ifdef BL_CONSOLE
#define STOP(value, whyP) stop(value, whyP)
#else
#define STOP(value, whyP) exit(value)
#endif

// What has been asked for while a signal is handled.
typedef enum Unwind
{
    UNWIND_NONE,
    UNWIND_ASKED,
    UNWIND_BEGUN
} Unwind;

// One signal that is being handled.
// The handlers of the frames from innerP up to nextP have been called for it.
// A later signal's search that reaches innerP continues from nextP.
typedef struct Signal
{
    struct Signal *outerP;          // the signal whose handler gave this one
    BlFrame *innerP;                // the last frame when this signal began
    BlFrame *nextP;
    struct Signal *passedP;         // the earlier signal to check for when a search continues from nextP
    Unwind unwind;
} Signal;

BlFrame *gBlFrameP;
int gBlValue;

static Signal *gSignalP;            // the most recent signal that is being handled

#ifdef BL_CONSOLE
// Prints why the program cannot continue, and ends the program.
static void
stop(int value, const char *whyP)
{
const char *textP;
int place;

    for( textP = "condition "; *textP; textP++ )
    {
        putchar(*textP);
    }
    for( place = 15; place >= 0; place -= 3 )
    {
        putchar('0' + (int)(((__word)value >> place) & (__word)7));
    }
    puts(whyP);
    exit(value);
}
#endif

// Calls a frame's handler and returns its value.
static int
callHandler(BlFrame *frameP, int *vectorP, int *mechanismP)
{
    return( (*frameP->handlerP)((int)vectorP, (int)mechanismP, (int)frameP->enableP) );
}

// Ends the routine of the frame lastP, and every routine that began after it.
// Each handler is called as its routine ends.
static void
unwind(Signal *signalP, BlFrame *lastP, int *mechanismP)
{
int vector[2];
BlFrame *frameP;

    signalP->unwind = UNWIND_BEGUN;
    do
    {
        frameP = gBlFrameP;
        // A signal that was handled inside this routine ends with the routine.
        while( signalP->outerP && (signalP->outerP->innerP == frameP) )
        {
            signalP->outerP = signalP->outerP->outerP;
        }
        gBlFrameP = frameP->outerP;
        signalP->innerP = gBlFrameP;
        vector[0] = 1;
        vector[1] = UNWINDING;
        callHandler(frameP, vector, mechanismP);
    } while( frameP != lastP );
    gSignalP = signalP->outerP;
    gBlValue = mechanismP[1];
    longjmp(lastP->back, 1);
}

// Calls the handlers for a signal, from the last frame on, until one deals with it.
// Returns the value that the handler gave, if the program is to continue.
static int
findHandler(int *vectorP, int isStop)
{
Signal signal;
int mechanism[2];
BlFrame *frameP;
Signal *passedP;
int isDone;

    mechanism[0] = 1;
    mechanism[1] = 0;
    signal.outerP = gSignalP;
    signal.innerP = gBlFrameP;
    signal.unwind = UNWIND_NONE;
    frameP = gBlFrameP;
    passedP = gSignalP;
    gSignalP = &signal;
    do
    {
        while( passedP && (passedP->innerP == frameP) )
        {
            frameP = passedP->nextP;
            passedP = passedP->passedP;
        }
        if( isStop )
        {
            // A handler can have changed the severity.
            vectorP[1] = (int)(((__word)vectorP[1] & ~(__word)SEVERITY) | (__word)SEVERE);
        }
        if( !frameP )
        {
            STOP(vectorP[1], " not handled");
        }
        signal.nextP = frameP->outerP;
        signal.passedP = passedP;
        isDone = callHandler(frameP, vectorP, mechanism);
        if( signal.unwind != UNWIND_NONE )
        {
            unwind(&signal, frameP, mechanism);
        }
        frameP = signal.nextP;
    } while( !(isDone & 1) );
    gSignalP = signal.outerP;
    return( mechanism[1] );
}

// Signals a condition, which is the first actual of the counted vector at an address.
// Returns the value that a handler gave.
int
BlSignal(int vector)
{
    return( findHandler((int *)vector, 0) );
}

// Signals a severe condition, after which the program cannot continue.
void
BlSignalStop(int vector)
{
    findHandler((int *)vector, 1);
    STOP(((int *)vector)[1], " continued after SIGNAL_STOP");
}

// Asks for an unwind when the handler that is running returns.
void
BlSetUnwind(void)
{
    if( !gSignalP || (gSignalP->unwind != UNWIND_NONE) )
    {
        STOP(UNWINDING, " from a SETUNWIND with no signal to unwind");
    }
    gSignalP->unwind = UNWIND_ASKED;
}
