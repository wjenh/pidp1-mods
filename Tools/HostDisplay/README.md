# HostDisplay, the PDP-1's displays for Linux C programs

`libpdp1display.a` is a library for C programs built by gcc on Linux.
A program linked with it draws on the Type 30 and Type 340 displays and
reads the light pen with the same calls a **c1** program uses.

It also uses the same code the emulator uses for most of its functionality, including
the light pen motion prediction algorithm.

The emulator is not needed and does not have to be running.

The display is shown by `t30dpy` or `t30dpy3`, just as for a pidp-1 program.
It connects to the program just as it does to the emulator.
Both Type 30 and Type 340 displays can be used simultaneously in one `t30dpy` window,
as can be done on the pidp-1.

The library has:
- the Type 30 point display
- the Type 33 symbol generator
- the Type 340 display with its character generator and subroutines
- the light pen for both displays with the emulator's motion prediction
- `findPen`, `trackPen`, `trackingParameters` and `targetCross`, the **c1** `type30` package

There is only one screen.
The Type 30's second screen and the Type 343 slave monitors are not supported.

*UsingC1.md* describes the display calls, *UsingType340Display.md* the Type 340's instructions, and
*UsingTheLightpen.md* the light pen.
This document covers what is different in a Linux program.

## Building the library

In this directory:

```
make
make -C Samples
```

The first builds `libpdp1display.a`, and the second builds the sample programs.

The library is compiled from the emulator's display sources, **c1**'s headers and **am1**'s character table.
Build the library again after any of them changes.

`make clean` removes the built library and `make -C Samples clean` removes the sample programs.

## A first program

This draws a line and a word on the Type 30 until it is stopped.

```
#include <stdio.h>
#include <pdp1/type30.h>
#include <pdp1/host.h>

int
main(void)
{
int x;

    if( !pdp1_display_open(0) )
    {
        fprintf(stderr, "The display port is not available.\n");
        return(1);
    }

    pdp1_display_wait(-1);
    t33_format(T33_SIZE(2) | T33_AUTOSPACE);
    for(;;)
    {
        for( x = -400; x <= 400; x += 4 )
        {
            __dpy(x, (x / 2));
        }

        t33_at(-60, -300, 0);
        t33_puts("Hello");
    }
}
```

Compile it with the library's include directory and link it with the library.
The library goes after the program's files.
The thread library must be included.

```
gcc -O2 -I/opt/pidp1-mods/Tools/HostDisplay/include -o first first.c \
    /opt/pidp1-mods/Tools/HostDisplay/libpdp1display.a -lm -lpthread
```

Start the program, then connect `t30dpy` to it.
Note that port 3410 is used.
This prevents conflicts with the emulator if it is also running.

```
./first &
t30dpy -p 3410
```

The program must be started first, `t30dpy` exits if nothing is listening on the port.

Never put **c1**'s `Include` directory on gcc's include path.
It has **c1**'s `<stdio.h>` and other standard headers, which are not for Linux.
The library's `include` directory has copies of the ones a program needs that are correct.

## The headers

| Header | What it has |
|---|---|
| `<pdp1/host.h>` | what gcc needs in addition to **c1**'s headers |
| `<pdp1/type30.h>` | the Type 30 and the Type 33 |
| `<pdp1/type340.h>` | the Type 340 |
| `<pdp1/lightpen.h>` | the light pen's aperture, included by the two above |
| `<type30/type30utils.h>` | `findPen`, `trackPen`, `trackingParameters` and `targetCross` |

`<pdp1/host.h>` is the only one specifically for this library.

| Name | Description |
|---|---|
| `__dpy`, `__dpyi` | Draw a point on the Type 30. **c1** has these built in. |
| `pdp1_display_open(port)` | Listens for `t30dpy` on a port. Returns 1, or 0 if the port is not available. |
| `pdp1_display_wait(ms)` | Waits up to `ms` milliseconds for `t30dpy` to connect, or forever if `ms` is -1. Returns 1 if it is connected, 0 if it is not. |
| `T340_LIST` | Marks a display list that a jump, save, or deposit word refers to. |
| `T340_ADDR(p)` | Returns the address of a word in that list at location p. |

`<type30/type30utils.h>` has a `#pragma library` line for **c1**.
gcc warns about it with `-Wall`, `-Wno-unknown-pragmas` turns the warning off.

A program cannot use names that start with `pdp1_`, `t33_` or `t340_` for its functions.
The library's internal names all start with `_pdp1_`, and a program can have a `display()` or any other function.

## The port

The default port is 3410.
It is not one the emulator uses.
A program can run at the same time one is running on the emulator with a `t30dpy` for each.

| To use | Do this |
|---|---|
| the default port | call `pdp1_display_open(0)`, but not required if just using the default |
| another port without a change to the program | set `PDP1_DISPLAY_PORT` in the environment |
| a fixed port | call `pdp1_display_open(port)`, which ignores the environment |

For example, to run two programs, each with a display:

```
./first &
PDP1_DISPLAY_PORT=3411 ./second &
t30dpy -p 3410 &
t30dpy -p 3411
```

The first point, character, or display list opens the default port if the program has not opened one.
If that port is not available, a message is printed on `stderr` and the program continues with nothing shown.
Use `pdp1_display_open` if the program should stop instead.

`t30dpy` can connect at any time, a program does not have to wait for it.
What is drawn with no `t30dpy` connected takes its usual time and is not seen.
Closing the `t30dpy` window does not end the program, another `t30dpy` can connect later.
If a second one connects it replaces the first.

The port is open to other machines, as the emulator's is.
To show the display on another machine, run `t30dpy -p 3410 hostname` there with the name of the machine
that runs the program.

## Speed

Each display runs at the speed of the original, which also keeps the display synchronized with the light pen.

| Drawing | Time |
|---|---|
| a point on the Type 30 | 50 microseconds, 20,000 points a second |
| a Type 33 character | 78 to 189 microseconds, by its visible dots and its size |
| a Type 340 display list | the time each of its instructions takes on the Type 340 |

The Type 30 calls sleep when it's not busy.
A program that only draws on the Type 30 uses little of the processor.
Time the program spends on other work is caught up if it is less than 5 milliseconds.

**The Type 340 can use an entire processor core while a display list runs.**
It runs in a thread of its own and times each instruction exactly, as in the emulator.
Points and vectors are too short to sleep between and a list of them uses nearly an entire core.
Characters are long enough and a list of text uses about a tenth of a core.

A list that jumps back to its start runs until `t340_stop` is called or the program ends.
To use less of the processor, end the list with `T340_HALT` and sleep between frames.

```
for(;;)
{
    t340_start(list);
    t340_wait();
    usleep(16000);
}
```

`t340_wait` sleeps while it waits.
A loop that calls `t340_flags` until the 340 stops does not.

## Type 340 display lists

A display list is an array of `int` built from the `T340_` macros.
A list with no jump, save, or deposit word needs nothing else.
It can be any array of up to 4,096 words.
The Type 340 reads the program's array directly and a program can change a list while it runs.
An array that is local to a function must not be in use by the Type 340 when the function returns.

A subroutine jump, save, or deposit word has only 13 bits for its address, too few for a Linux pointer.
An array that uses any of these is declared with `T340_LIST` and the word's address is created with `T340_ADDR`.
This applies to the array it jumps to also.

This list draws a box and jumps back to its start.

```
#include <stdio.h>
#include <pdp1/type340.h>
#include <pdp1/host.h>

#define JUMP 8              // where the jump back is in the list

static int box[] T340_LIST =
{
    T340_SCALE(0) | T340_INTENSITY(5) | T340_NEXT(T340_POINT),
    T340_Y(400) | T340_NEXT(T340_POINT),
    T340_X(400) | T340_NEXT(T340_VECTOR),
    T340_DELTAX(100) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAY(100) | T340_UP | T340_VISIBLE,
    T340_DELTAX(100) | T340_LEFT | T340_VISIBLE,
    T340_DELTAY(100) | T340_DOWN | T340_VISIBLE | T340_END,
    T340_NEXT(T340_SUBROUTINE),
    0                       // main stores the jump here
};

int
main(void)
{
    box[JUMP] = (T340_JUMP | T340_NEXT(T340_PARAMETER) | T340_ADDR(box));
    t340_start(box);

    printf("Press Enter to end.\n");
    getchar();
    return(0);
}
```

- gcc does not accept `T340_ADDR` in an initializer.
  Store the word before the list is started.
- `(int)box`, which **c1** programs use, compiles in gcc with only a warning and gives a wrong address.
- A `T340_LIST` array is static or global, and is not `const`.
- All `T340_LIST` arrays share one area and a jump reaches only the first 8,192 words of it.
- The Type 340's address wraps at 4,096 words, as on the PDP-1,
  and a list cannot cross from one 4,096 word bank of the area to the next.
  A program whose `T340_LIST` arrays total less than about 4,000 words will always be safe.
  If the area is larger than 4,096 words, the library prints a message when the first list is started.
  Higher words can be used as long as they don't contain any of the subroutine instructions.

If the Type 340 is sent to an address that has no list, the library prints a message and stops it.

The Type 340 calls can be made from any thread.
The Type 30 and Type 33 calls must all be made from one thread.

## Programs for both compilers

A source file can be compiled by both **c1** and gcc.
**c1** defines `__PDP1__`, and a list needs neither `T340_LIST` nor `T340_ADDR` for it.

```
#include <pdp1/type340.h>
#ifdef __PDP1__
#define T340_LIST
#define T340_ADDR(p) ((int)(p))
#else
#include <pdp1/host.h>
#endif
```

A program that uses neither needs only the `<pdp1/host.h>` line, under `#ifndef __PDP1__`.

Some of what **c1** has cannot be used with gcc.

| In c1 | With gcc |
|---|---|
| `__type340("...")` | Use `t340_text`, which packs a string when the program runs. |
| sequence breaks, `<pdp1/sbs.h>` and `#pragma interrupt` | Use `t340_flags` or `t340_wait`. |
| `__asm` | Write the code in C. |
| the test switches and other devices | There are none supported. |

Words are also different.
An `int` is 32 bits, not 18, and negative numbers are two's complement, not one's complement.
The displays use only the low 18 bits of a word.
A calculation that depends on an 18-bit result gives a different one unless 1's complement rules are followed.

## Differences from the PDP-1

- `__dpyi` takes the same 50 microseconds as `__dpy`.
  On the PDP-1 a `__dpyi` that is executed too soon after a previous one loses a point.
  Here it waits and no point is lost.
- A light pen hit is only the value a call returns.
  There are no program flags and no `cks` status.
- `pen_aperture` changes only the aperture.
  On the PDP-1 it also moves the Type 30's position to the center of the screen.
  The aperture is `PEN_APERTURE200` until the program sets it.
- The Type 33 starts at size 0 with no gap between characters.
  On the PDP-1 a program must call `t33_format` before its first character.
- A Type 33 character that crosses the center of the screen is drawn evenly.
  On the PDP-1 its dots past the center are one unit to the left, or one unit down.

The pen is checked once for each Type 33 character at the lower left corner of the next character.
With `T33_AUTOSPACE` set, that corner is past the gap.
Use an aperture large enough to see it from the character, such as `PEN_APERTURE300`.

## The samples

Each one runs until it is interrupted and each also compiles with **c1**.
Start the sample first, then `t30dpy -p 3410`.
The pen is on the screen while the left mouse button is pressed.

| Sample | Displays | What it does |
|---|---|---|
| `drawLines` | Type 30, Type 33, pen | Draws with the pen. Drag the cross and when done touch *Draw* to see what was drawn. *Done* starts again. |
| `findAndFollow` | Type 30, Type 33, pen | Finds the pen and then moves a cross with it. *Reset* starts again. |
| `bounce` | Type 340 | Bounces a ball. It changes its list for each frame, running it once each time. |
| `dual` | Type 30, Type 33, Type 340 | Shows text using the Type 30 and 340 displays simultaneously. The Type 340's list runs autonomously. |

## Messages

The library's messages go to `stderr` and start with `pdp1 display:`.

| Message | What to do |
|---|---|
| `can't listen on port N, nothing will be shown` | Another program has the port. End it, or set `PDP1_DISPLAY_PORT`. |
| `PDP1_DISPLAY_PORT is not a port number, nothing will be shown` | Set it to a number from 1 to 65535. |
| `T340_ADDR was given a word that is not in the first 8192 of the T340_LIST arrays` | Declare the array with `T340_LIST`, or reduce the total size of the arrays. |
| `the T340_LIST arrays are more than 4096 words, ...` | Make sure that no list crosses the 4096th word. |
| `the 340 was sent to address N, where there is no list, and was stopped` | Check the list's jumps, and that it ends with `T340_HALT` or a jump. The address is in octal. |
| `can't start the 340's thread` | The system has no more threads for the program. |

## Testing the library

```
bash Tests/runTests.sh ../.. ~/hostDisplayTests
```

The first argument is the root of the pidp1-mods tree and the second is a directory for the test's files.
The tests use neither the emulator nor `t30dpy`.
The last line shows the number of tests that failed.
Some tests measure time and can fail on a busy machine.
