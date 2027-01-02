// condition.h - what a routine with an ENABLE needs in its C.

#ifndef _BL_CONDITION_H
#define _BL_CONDITION_H

#include <setjmp.h>

// One call of a routine that has an ENABLE.
typedef struct BlFrame
{
    struct BlFrame *outerP;         // the frame that began before this one
    int (*handlerP)();
    int *enableP;                   // the counted vector of the ENABLE's actuals
    jmp_buf back;
} BlFrame;

extern BlFrame *gBlFrameP;          // the last active frame
extern int gBlValue;                // what a routine returns when it is unwound

#endif
