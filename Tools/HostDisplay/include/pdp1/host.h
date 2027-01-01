// pdp1/host.h - what a program built by gcc needs to use the PDP-1's displays in addition to the
// headers a c1 program uses.
// Put its #include inside #ifndef __PDP1__ in a program that is for both compilers.
//
//     __dpy(x, y)          draws the point (x, y) on the Type 30 and waits for it
//     __dpy(x, y, level)   the same at an intensity level 0 to 7
//     __dpyi(x, y)         the same as __dpy, the IOT wait logic is not implemented
//     __dpyi(x, y, level)  the same at an intensity level 0 to 7
//
// c1 compiles these itself, and <pdp1/type30.h> describes them.
// Here each one takes the 50 microseconds a point takes on the PDP-1, so a __dpyi never loses
// the point before it as it could in the emulator.
// A Type 33 character also takes its time on the PDP-1, 78 to 189 microseconds.
//
// The displays are shown by t30dpy as usual.
// The port is the one passed to pdp1_display_open.
// A port of 0 means the one in the environment's PDP1_DISPLAY_PORT, or PDP1_DISPLAY_PORT_DEFAULT
// if it is not set.
// The first point, character, or list drawn opens port 0 if the program has not opened one.
// A point drawn with no t30dpy connected takes its usual time and is not seen.
// A t30dpy can exit and another can connect at any time, a second one replaces the first.
//
// Only one thread of a program can draw on the Type 30.
// Any thread can call the Type 340's functions.
//
// The Type 340 runs its lists in a thread of the library at the same speed it has on the PDP-1.
// That thread can use an entire processor while a list runs.
// A list is an ordinary array of int of up to 4096 words and the 340 reads it directly.
//
// A jump, save, or deposit word has only 13 bits for an address.
// An array that one of them references or that has a save or deposit word in it must be a T340_LIST and
// its address is given bt T340_ADDR.
//
//     static int loop[] T340_LIST = { ..., T340_NEXT(T340_SUBROUTINE), 0 };
//
//     loop[LAST] = (T340_JUMP | T340_NEXT(T340_PARAMETER) | T340_ADDR(loop));
//
// gcc does not accept T340_ADDR in an initializer so the program stores the word before it starts
// the list.
// A T340_LIST array is static or global and not const.
// Multiple can be declared.
// All of them together can have 8192 words and none can cross the 4096th word boundary.
// The library reports an address that is not in them and stops the 340 if it is referenced.
//
// A program for both compilers defines the two for c1 as no-ops.
//
//     #ifdef __PDP1__
//     #define T340_LIST
//     #define T340_ADDR(p) ((int)(p))
//     #else
//     #include <pdp1/host.h>
//     #endif
//
// c1's __type340("...") cannot be written for gcc,  t340_text creates the same words.
//

#ifndef _PDP1_HOST_H
#define _PDP1_HOST_H

#define PDP1_DISPLAY_PORT_DEFAULT 3410  // clear of the emulator's 3400 to 3403

// Listens for t30dpy on a port.
// Returns 1 if the library is listening there, 0 if the port is not available or the library is
// already listening on another one.
int pdp1_display_open(int port);

// Waits up to ms milliseconds for t30dpy to connect, or without a limit if ms is -1.
// Returns 1 if it is connected, 0 if it is not.
int pdp1_display_wait(int ms);

// The functions behind __dpy and __dpyi, which supply the level when it is left out.
int pdp1_dpy(int x, int y, int level);
void pdp1_dpyi(int x, int y, int level);

// The function behind T340_ADDR.
int pdp1_t340_address(const int *wordP);

#define T340_LIST __attribute__((section("t340lists")))
#define T340_ADDR(p) pdp1_t340_address(p)

// The 4 is <pdp1/type30.h>'s T30_LEVEL, which a program need not have included.
#define __dpy(...) _PDP1_POINT(pdp1_dpy, __VA_ARGS__, 4, 0)
#define __dpyi(...) _PDP1_POINT(pdp1_dpyi, __VA_ARGS__, 4, 0)
#define _PDP1_POINT(function, x, y, level, ...) function((x), (y), (level))

#endif
