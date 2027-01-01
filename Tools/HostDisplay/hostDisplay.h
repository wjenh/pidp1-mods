// What the library's files share, not for the programs that use it.
//
// 01-Jan-2027 Claude - initial version

#ifndef HOSTDISPLAY_H
#define HOSTDISPLAY_H

#include <stdint.h>

#define SCREEN 0                // the emulator's number for the one screen used here
#define SCREEN_MASK 01777       // a screen coordinate, 0 to 1023
#define USEC ((uint64_t)1000)   // in ns

// Where the Type 30 was last sent.
// A point and a character both start from it and change it.
typedef struct
{
    int x;                      // screen coordinates
    int y;
    int intensity;              // as t30dpy takes it
} Beam;

// Opens the default port if the program has not opened one.
void ensureOpen(void);

// Returns the one Type 30's beam.
Beam *type30Beam(void);

// Returns a Type 30 coordinate as a screen one.
int toScreen(int coordinate);

// Charges the Type 30 for ns of its time, and sleeps if it is ahead.
void paceType30(uint64_t ns);

#endif
