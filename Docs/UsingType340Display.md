# Using the Type 340 display for the PDP-1

This document describes the Type 340 display and how to use it.

This is version 1.25\
Edit date 1-Jan-2027\
Correct what sets the stop flag, what *drs* resumes, and a *vector continue* of length 0. Fix various typos.

## What is it?

The Type 340 display was a successor to the original Type 30 point-plotting display. It was used on just about all
of DEC's 18-bit computers, definitely PDP1's, 4's, 6's, 7's and 10's.
It was also used on other computers from other companies.

While it seems to have used the same CRT and deflection circuitry as the Type 30, it added vector drawing, sprites,
character drawing both vertically and horizontally, as well as point plotting and lightpen support.

It could also drive up to 16 additional Type 343 'slave' monitors.
These seem to have been the regular Type 30 display without any circuitry other than the analog deflection
and lightpen circuitry.

It could run independently requiring minimal interaction by a program.
It accomplished this by having what was essentially its own simple computer which fetched its instructions
directly from main memory via a high-speed channel.

With the Type 347 Subroutine Interface, it had multi-level graphic subroutine support for its instructions.

It also added the Type 370 High Speed Lightpen which was necessary given the speed at which dots
can be drawn, over 30 times faster than the Type 30.
The original lightpen for the Type 30 display required 10's of microseconds to respond, which is why
the 'hit' wasn't detected until the dpy delay of up to 45 microseconds had elapsed, totally unacceptable
for the Type 340.

Character drawing required the addition of the Type 342 Character Generator.
It supported one or two character sets, at least one of which was field-modifiable.
With only one character set, selecting second set mode changed the drawing of the characters from horizontal
to vertical.

This implementation is complete, it has all of the optional features.

The primary reference for the display is the *H_340_Precision_Incremental_CRT_System* document from Nov 1964.
This document does not provide all the information about use, but summarizes the operation and describes the
support added as an **am1** *include* file.

## The instruction set

8 instructions are provided, some with suboperations.
They are:

- Parameter, basic control over intensity, size, lightpen operation, and interrupt enable
- Point, similar to the Type 30 dpy IOT, move to a location and draw a point
- Slave, enable one or more of attached Type 343 monitors and each's lightpen enable control
- Character, draw a string of characters, shifted and unshifted
- Vector, draw a vector in a direction and length relative to the current position
- Vector continue, draw a vector in a direction from the current location to the edge of the screen
- Increment, draw a pattern by moving one dot spacing up, down, right, left, or diagonally and repeat
- Subroutine, perform a jump, a call, or set up for multi-depth calls

In operation, a single IOT tells the 340 where its program is located in memory, which can be in any bank.
It then executes instructions until it hits a stop condition or sees a lightpen hit if lightpens are enabled.

It is important to stress that a display program runs without any interaction with the PDP-1 program until it
needs to, which can be never, it is autonomous.

## Execution flow

At any time, the 340 is in one of three states, *halted*, *running*, or *paused*.
It is initially in the halted state.
The original hardware did not initialize the scale or intensity, they had random values.
This emulation initializes scale and intensity to 0, which sufficiently matches the original behavior.

When a *dla*, *display load address counter* IOT is issued it enters running state and remains in that state
until it executes a *halt* instruction, an edge violation occurs, or a lightpen hit is seen.
The program mode is always *parameter*, so the first word of the display list must be a valid
parameter command.

For a *halt*, it enters the halted state and sets the *stop* flag which can be tested with the
*dss*, *display skip on stop interrupt* IOT.
If the *halt* also specifies *interrupt*, it will also issue a break request to SBS channel 0.

For an edge violation, it enters the halted state and sets the horizontal or vertical edge violation flag or both.
These can be tested with the *dsh* and *dsv* IOTs.
An edge violation does not set the *stop* flag.
A program that waits for the display to halt for either reason should test all three flags with *dss dsv dsh*.
An edge violation will also issue a break request to SBS channel 0 unless *specialinterrupt* has disabled it.

Stopping the PDP-1 with the Stop switch also halts the display and sets the *stop* flag.
No break request is issued.
The Continue switch does not restart the display, the program must issue a *dla*.

For a lightpen hit, if enabled, it enters the pause state and sets the lightpen flag which can be tested with the
*dsp*, *display skip on light pen flag*, IOT.
Only for this case, the display program can be resumed from where it was executing by issuing a *drs*,
*display resume sequence* IOT.
If interrupts have been enabled by the user program, it will also issue a break request to SBS channel 0.

While running or paused, it is always in a *current mode*, which is which of the 8 instructions is executing.

The *parameter*, *slave*, *point*, and *subroutine* commands have a field to specify the mode to enter
next.

The *vector*, *vector continue*, *character*, and *increment* commands always set *parameter* as the next mode
when they complete.
This is because they execute a sequence of their own operations until a *end* flag is seen in their current
subcommand.
That command completes, then parameter mode is entered automatically.

It can be tricky to keep track of all of this, so careful attention must be paid.
For example, if no halt is encountered, the 340 will happily keep going through main memory executing random
instructions.
This can lead to some interesting displays.

## The IOTs

The display is controlled by 3 IOTs with a total of 8 standard subinstructions and 1 non-standard addition.
Of these, only one is needed to start a display program.
The rest are for determining the status of the display.

The assigned IOTs are 15, 16, and 17. It apparently was not unusual for different installations to use
different IOT assignments.

- dla - display load address, start a display program at the address in the IO register - see note
- drs - display resume sequence, used to resume after a lightpen event
- dcf - display clear flags, clears the flags that the skip IOTs below test
- dra - display read address counter, the last address executed
- drc - display read coordinates, the x and y position of the lightpen hit
- dsp - display skip on lightpen flag
- dss - display skip on stop
- dsv - display skip on vertical edge violation
- dsh - display skip on horizontal edge violation

In more detail:

Only one IOT, dla, takes a value passed in the IO register.\
Only two standard IOTs return a value, dra and drc, both in the IO register.\

| IOT | pdp-1 opcode | input | output | notes |
|-----|--------------|-------|--------|-------|
| dla | 720015 | IO has program address | none | full 16 bit address, see note 1 |
| drs | 720115 | none | none | resumes execution after a lightpen hit, does nothing if the display is halted |
| dcf | 720215 | none | none | clears the lightpen, stop and edge violation flags; it neither starts nor stops the display: a running display keeps running, a halted one stays halted |
| dra | 720016 | none | IO has current execution address | if the 340 is halted, will be the next location to execute |
| drc | 720116 | none | IO has the last lightpen hit coordinates | see note 2 |
| dsp | 720117 | none | none | dsp, dss, dsv, dsh can be combined, see note 3 |
| dss | 720217 | none | none ||
| dsv | 720417 | none | none ||
| dsh | 721017 | none | none ||

**Note 1** - the address is a full 16 bit address, any location in any bank can be used without
enabling extended memory.
Memory access by the 340 is via a high speed dma channel and is independent of any pdp-1 memory mode.

**Note 2** - The x and y coordinates do not include the least-significant-bit of the screen coordinate, the values
are x >> 1 and y >> 1.
The x coordinate is in IO bits 0-8, the y coordinate in bits 9-17.
The values are indeterminate if there has not been a lightpen hit.

**Note 3** - All of the skip subcommands can be combined, just as for the normal PDP-1 skip instructions, e.g.\
dsv dsh dss

## Motion prediction

In order to match the performance of the Type 370 lightpen in the modern Linux world,
some hidden trickery had to be done.
The original lightpen was an immediate-response coincidence detector of an illuminated dot's coordinates.
However, with modern raster displays the pseudo-lightpen position derived from mouse coordinates might
not match the actual mouse position if it is moving quickly due to delays in not only the TCP/IP stack
but from the Linux scheduler causing significant stalls.

The motion predictor is a time-based cascaded exponential moving average filter,
one for velocity and one for acceleration.
The acceleration filter is dual slope, one alpha value for acceleration and a separate one for deceleration.
The dual slope allows compensating for overshoot for rapid halts of the mouse movement.

The result of the filters is used to drive a nonlinear motion estimator with overshoot compensation
to give the probable current mouse coordinates even if the position
doesn't match the display client's reported lightpen hit coordinates.

This provides very fast target tracking and is totally transparent, it is implemented in the core
display logic shared by this and by the Type 30 display emulation.
Previously, this was a configurable feature and had a special IOT subcommand for using it, drp.
That is now identical to drc, the #define for the subcommand is kept only for backwards compatibility.

## Scale factor

A scale factor can be set via the *parameter* command.
This can be confusing.

Scaling can be specified as 0, 1, 2, or 3 and changes pixel spacing by a factor of 1, 2, 4, or 8.
It affects only *relative* motion.

An absolute move goes to the coordinates specified.\
For drawing vectors, characters, or increments the spacing between each plotted point is increased by the scaling
factor.

This has the effect of magnifying what is being drawn.
For example, a vector command of length 10 will be drawn as 10, 20, 40, or 80 in length and the new position
will be adjusted accordingly.

## Command details

This lists the provided definitions for the various commands and shows the format of the commands.
It is not exhaustive, refer to the original manual mentioned at the beginning of this document.

Unless otherwise specified, the settings for each command are or'd together.

## Parameter

The definitions relevant to this are:

- parameter - the command itself
- next(command) - set the next command to execute, if not set defaults to parameter
- scale(0-3) - set the spacing between displayed dots, 0 is 1 pixel, 1 is 2, 2 is 4, and 3 is 8 pixels
- intensity(0-7) - set the intensity, 0 the dimmest, 7 the brightest
- lpon - enable the lightpen
- lpoff - disable the lightpen
- halt - enter the stopped state, set the stopped flag
- interrupt - if halt is set, also initiate a channel 0 break
- charsets(1,2) - change between single and dual character sets mode
- specialinterrupt - enable or disable interrupts from a lightpen hit or edge violation, nonstandard

Example:
```
parameter scale(2) intensity(4) lpon next(vector)
```

The added *charsets* setting allows switching between one and two character sets.
The original hardware could have one or two, but it was a wired-in feature.
This allows emulating either configuration.
The default setting comes from the system config file.

The character set selection automatically resets to the configuration default if *charsets* is not explicitly
used after a *dla*.

The added *specialinterrupt* setting allows the original unmaskable light pen and
edge violation interrupts to be disabled.
The original was quite inconvenient if other code was using the interrupt system.
If disabled, a light pen hit will only set the status flag and pause execution, an edge violation
will set the status flags and halt.

The default setting is enabled to match the original behavior.
It reverts to enabled on each *dla*, so a program that wants it off sets it in its own display list.

## Slave

There are four groups of four displays, 16 in total. The actual number is (and was) implementation dependent.

- slave - the command
- next(mode) - the standard selector for the next command
- group(0-3) - selects a group of 4 displays
- slave1(x) - first display in a group, x below
- up to slave4(x)
- enabled - the display is enabled, it will display the same image as the primary display
- lpenabled - the lightpen for the display will be tracked, assuming the primary is enabled

Example:
```
slave group(0) slave1(enabled|lpenabled) slave2(enabled) next(vector)
```

## Point

Move to a point, draw if enabled

- point - the command
- next(mode) - the standard selector for the next command
- x(xcoord) - specify the x location, 0-1023, 0 being the left side
- y(ycoord) - specify the y location, 0-1023, 0 being the bottom
- show - display the point, else just move

Example:
```
point x(100) y(500) show next(point)
```

## Character

This is one of the special case commands that executes a string of subcommands until it sees an end
character.

Using the *end* character is **mandatory** to terminate a character string!

There are up to 2 character sets each with 64 characters, one of which in each is an escape character, 037.
Characters are packed 3 to a word. Words will be fetched and displayed until an escape character is seen,
in which case the mode reverts to *parameter*.

One or two character sets can be enabled in the */opt/pidp-1/mods/pidp1.config* file, the option is *two340charsets*. 
Also see the section on *Parameter*.

**IMPORTANT** - these *are not* concise/flexo characters!

The easiest way to create a character string is to use the **am1** *type340* directive.
See *The character sets* below for the binary character codes.

- character - the mode name

Example:
```
parameter next(character)
100514
141737
```
This displays 'HELLO' and enters parameter mode.\
See the document *TYPE_340_Programming_Manual DECUS NO. 7-13* for details.

## Vector

Draw a vector relative to the current position.
Like *character*, it consists of a list of subcommands that will be fetched until one with the *end* flag
is seen.

- vector - the mode name
- up - draw upwards
- down - draw downwards
- left - draw left
- right - draw right
- deltay(length) - limited to 0-127 decimal
- deltax(length) - limited to 0-127 decimal
- visible - display the vector, else just move
- end - stop and return to *parameter*

The directions and endpoints determine the angle and length of the vector.

Example:
```
parameter next(vector)
up deltay(10) right deltax(50) visible end
```
Draw a line from the current location to a point 10 display points up and 50 to the right.

If a vector runs off any edge, this causes an *edge violation*, which stops processing.\
If interrupts are enabled, a break request will also occur.

The current x and/or y positions will be reset to the edge of the opposite side from the violation.\
For example, running off the right side of the screen will reset x to 0, the opposite side.

But why is there an invisible vector mode? Why not just use *point*?

It's because it takes the vector operation only 1 microsecond per pixel to move, while *point* takes
a fixed 35 microseconds.
For short moves, vector is faster.

**NOTE** A request with a length of 0 will draw nothing, but is still a valid vector,
execution continues as normal.

## Vector continue

This is very similar to *vector*, except the endpoints only establish the angle.
A line will be drawn from the starting point until it hits an edge.
It is a single-word command, hitting an edge returns to *parameter* mode.

It *does not* cause an edge violation or interrupt!

- vcontinue - the mode name
- visible - display the vector, else just move

Example:
```
parameter next(vcontinue)
up deltay(10) right deltax(50) visible
```
This will draw a vector at the same angle as the example above, but it will continue until it hits an edge.

**NOTE** A request with a length of 0 will draw nothing.
It halts the display and sets the *stop* flag, the same as a *halt*.
No edge violation or interrupt will occur.

## Increment

This is an interesting command. Like *vector* etc, it is a list of subcommands that are executed until a word
with the *end* flag is executed.
Each word contains 4 subfields, each of which, in succession, moves the current display point one position in
any of 8 different directions and optionally displays it.
This can be used to draw sprites or complex shapes. It is how the sine wave is displayed in the *type340demo.am1*
example.

- increment - the mode name
- set1(x) - the first move in a word
- set2(x) - the second move in a word
- set3(x) - the third move in a word
- set4(x) - the fourth move in a word
- incup - move up
- incdown - move down
- incleft - move left
- incright - move right
- visible - the 4 points are displayed, applies to all of them
- end - finish and return to *parameter* mode

Example:
```
parameter next(increment)
visible set1(incup) set2(incdown|incright) set3(incdown|incleft) set4(incup|incleft) end
```

Draws 4 points in a diamond shape and returns to *parameter* mode.

## Subroutine

This has 3 subcommand variants.\
Save, below, uses a special register, the *ASR*, address save register.
All take an address, a 13-bit address(!). This means they can only address bank 0 and bank 1.

- subroutine - the mode name
- jump - subcommand to jump to a location, like the PDP-1 *jmp* instruction
- save - subcommand to jump and save the return address, similar to *jsp*
- deposit - this one is a bit difficult to understand, but it is used for nested subroutines

Examples:
```
    parameter next(subroutine)
    jump foo next(vector)

    parameter next(subroutine)
    save bar next(increment)

    parameter next(subroutine)
    deposit zip next(vector)
```
For *jump*, control transfers to the commands at location foo, exactly the same as a normal PDP-1 *jmp*.

The *save* subcommand only works if the code it calls ends by leaving *vector*, *vector continue*,
*character*, or *increment* mode;
a *vector* or *increment* command that specifies *end*, the end character of a *character* string,
or a *vector continue* reaching an edge.
When this happens, control transfers back to the location one after the original *save* and *parameter* mode is set.
An edge violation that stops the display does not return, and a *dla* starts its program with no *save* pending.

The *deposit* subcommand places a constructed command in the location it addresses which will be
a *jump (asr) + 1*, one location past the last *save* command.
It also clears any pending *save*.
See the *Type 340 Programming Manual*, noted above, to see just how this makes sense.

## Edge violations and lightpen hits

Unlike the Type 30 display, there is no automatic wraparound at the edges of the screen.
Any movement past an edge is a hard error.
This will halt processing and set a horizontal or vertical or both edge violation flag that can be
checked with the skip IOTs above.
The display must be restarted with a *dla* to continue.
A violation will also cause an interrupt unless the nonstandard *specialinterrupt* flag has been set via *parameter*,
a *sequence break*, assuming the SBS system has been enabled.

If enabled, a lightpen hit will also immediately halt the display, but it *can* be resumed via the *drs* IOT.
If given before a new *dla*, display list execution will resume from where it left off.
In increment mode the display stops after the move whose point was hit with the rest of that word's
moves not yet drawn; *drs* draws them.
In character mode the display stops after the last character of the word.
If one of those characters runs off an edge, the display is halted and *drs* cannot resume it.
The *drs* then sets the *stop* flag and the display must be restarted with a *dla*.
A mandatory interrupt will also be issued, the same as for an edge violation, unless disabled with the
nonstandard *specialinterrupt* flag.

When the display halts because of a lightpen hit, the location of the hit can be fetched via the *drc* IOT.
When resumed, the lightpen is automatically disabled.
It must be enabled again via a *parameter* command.

**After a lightpen hit**, resume with *drs* if you want the rest of your display list to execute.

A lightpen that is held down sees every lightpen-enabled point drawn within its aperture every time
the point is drawn, whether the pen is moving or not.
A program tracking the pen gets a hit on each rendering of those points for as long as the pen is down.

What the program does after the hit decides whether the rest of the display gets drawn:
- *drs* resumes the display where it paused.
  The lightpen is disabled by the resume and the rest of the display list is drawn without further hits.
  The pen is enabled only when a *parameter* command turns it on again.
  The result is one hit per pass through the display program.
- *dla*, used to change the position of the points hit or to modify the display list, starts the
  display again with the lightpen enabled.
  The pen is still on the display, the display restarts at the new address, and if execution causes the points to be
  redrawn, the hit repeats until the lightpen is lifted.
- Restarting from before the point that caused the hit with the lightpen enabled will loop on the point
  for as long as the pen touches them and nothing after that point in the display program will be drawn.

After a lightpen hit, save the coordinates with *drc*, take whatever program action you want,
then resume with *drs*.
You can then reenable the lightpen in your next pass, allowing the entire display list to be processed.

## Timing

The Type 340 has some fairly complex timing and most of the drawing commands have variable timing.
Even more confusing, the timing differed depending upon which computer was the host.
Every word the display fetches starts with a setup delay, which DEC adjusted from 1.0 to 2.8 usecs
depending on the computer; the PDP-4, a slow machine, used 2.8.

On the PDP-1 the delay runs inside the 5 usec high speed channel word-fetch cycle,
which puts the PDP-1's setting at about 1 usec.
Therefore, a parameter or point word costs no setup time beyond its fetch, and a *dla* starts the display on
its first word immediately.

Vector, vector continue and increment words take a 0.5 usec setup time before their first move.
Character words take their 0.5 usecs between characters instead, see below.

On the hardware the display asked for its next word as soon as it was done, but the PDP-1 granted it only at the
end of one of its 5 usec cycles, each word took a whole number of cycles.
The emulator does not round to cycles, a parameter or point word takes exactly its cycle, as on the hardware,
and a longer word averages about 1 usec less than the hardware's.

Interestingly, the scale factor does not affect the positioning time.
The display could apparently move its beam up to 8 real pixels within the 1 usec move timing window.

Here are some of the basic timings:

- every command fetch from main memory takes 5 usecs via high speed channel 3
- a vector, vector continue or increment word has the 0.5 usec setup time noted above
- a point command always takes 35 usecs, but see below
- vector and vector continue take 1.5 usecs for each step of the display's rate multiplier, whether or
  not the point is displayed, a 1 usec move and a 0.5 usec intensify delay.
  A vector runs 2^n steps, n the number of bits in the larger of its x and y lengths, at least 3,
  regardless of the number of points drawn but the last point is free.
  With its setup time a vector of length 7 or less takes 11 usecs, one of 64 to 127 takes 191 usecs plus its fetch
- increment takes 1.5 usecs for each move, whether or not the point is displayed;
  a move whose point is hit by the lightpen takes 1 usec before the display stops
- a *drs* that resumes the display after a lightpen hit takes 1.5 usecs before the display resumes,
  but there is no DEC documentation surviving for character, so the assumption is:
- character takes 1.5 usecs for each step the Type 342 character generator moves the beam, whether or not
  the point is displayed: a 1 usec move, then a 0.5 usec intensify delay.
  A character takes up to 30 1.5 usec steps along a path the 342 hardwired for each character and the next character
  starts 0.5 usecs after it ends.
  The 342's paths are not documented, the emulator gives each character the shortest path from its
  start through its displayed points to the next character's start: a space 7 steps, 11 usecs with the
  0.5 usecs after it; an I 17 steps, 26 usecs; an H 24 steps, 36.5 usecs; the longest real character 26 steps.
  A carriage return takes 9 steps and a line feed 12.
  The shifts and the end character take only 0.5 usecs.
  A backspace takes 7 steps, as a space does.
  An accent goes back over the previous character and returns to the current one, taking 12 steps for `
  and 15 for ^.
  A vertical character takes the same steps as a horizontal one, an approximation, where the 342
  starts the next vertical character is not documented.
  The points are still drawn column by column, left to right, each column bottom to top

When using the point command, the order of the x and y coordinates drastically affects the timing.

Setting the y position does not incur the 35 usec delay as long as it does not have the display flag set,
which should generally be the case.

Setting the x position *always* causes a 35 usec delay.

If moving in both axes, set y without visible first, then x.
If moving only in the y axis, then visible will be set and the 35 usec delay will occur.

Setting both x and y with visible set on both will cause a 70 usec delay!

## The character sets

Two character sets are included.

Somewhat confusingly, *upper shift* selects character set 1, while *lower shift* selects character set 2.

The second is available if configured via the *two340charsets=yes* directive in the pidp-1 config file
or it has been set in the *parameter* command.

If it is not enabled, then using a lower case shift means to display the character set 1 text vertically.

Both character sets have special escape characters with specific meanings:

| Character code | Meaning |
|-----------------|-----------|
| 033 | linefeed, 12 units down |
| 034 | carriage return |
| 035 | upper shift |
| 036 | lower shift |
| 037 | end |

When using the **am1** *type340* directive to create strings of text, the following escape sequences
can be used:

| Escape sequence | Meaning |
|-----------------|-----------|
| \\e | end |
| \\U | upper shift+ |
| \\L | lower shift+ |
| \\A | automatic shift+ |
| \\b | backspace* |
| \\n | newline, a carriage return** |
| \\l | linefeed |
| \\r | carriage return** |
| \\s | superscript* |
| \\u | subscript* |
| \\00 | 1 or 2 octal digits 0-7 |

The characters marked with an asterisk, *, are only valid when character set 2 is in use.\
If octal digits are given, a character of that octal value is inserted.

** - newline maps to carriage return because the Type 340 treats a cr as cr-lf internally.

For the shift escapes, marked with a +, explicitly shifting disables automatic shifting
until the command completes or until automatic shifting is enabled again.

Character set 1

| Octal value | Character |
|-------------|-----------|
| 00 | blob |
| 01 | A |
| 02 | B |
| 03 | C |
| 04 | D |
| 05 | E |
| 06 | F |
| 07 | G |
| 10 | H |
| 11 | I |
| 12 | J |
| 13 | K |
| 14 | L |
| 15 | M |
| 16 | N |
| 17 | O |
| 20 | P |
| 21 | Q |
| 22 | R |
| 23 | S |
| 24 | T |
| 25 | U |
| 26 | V |
| 27 | W |
| 30 | X |
| 31 | Y |
| 32 | Z |
| 33 | LF |
| 34 | CR |
| 35 | HORIZ |
| 36 | VERT |
| 37 | ESC |
| 40 | space |
| 41 | ! |
| 42 | " |
| 43 | # |
| 44 | $ |
| 45 | % |
| 46 | & |
| 47 | ' |
| 50 | ( |
| 51 | ) |
| 52 | * |
| 53 | + |
| 54 | , |
| 55 | - |
| 56 | . |
| 57 | / |
| 60 | 0 |
| 61 | 1 |
| 62 | 2 |
| 63 | 3 |
| 64 | 4 |
| 65 | 5 |
| 66 | 6 |
| 67 | 7 |
| 70 | 8 |
| 71 | 9 |
| 72 | : |
| 73 | ; |
| 74 | < |
| 75 | = |
| 76 | > |
| 77 | ? |

Character set 2

| Octal value | character |
|-------------|-----------|
| 00 | blob |
| 01 | a |
| 02 | b |
| 03 | c |
| 04 | d |
| 05 | e |
| 06 | f |
| 07 | g |
| 10 | h |
| 11 | i |
| 12 | j |
| 13 | k |
| 14 | l |
| 15 | m |
| 16 | n |
| 17 | o |
| 20 | p |
| 21 | q |
| 22 | r |
| 23 | s |
| 24 | t |
| 25 | u |
| 26 | v |
| 27 | w |
| 30 | x |
| 31 | y |
| 32 | z |
| 33 | LF |
| 34 | CR |
| 35 | HORIZ |
| 36 | VERT |
| 37 | ESC |
| 40 | space |
| 41 | ??? |
| 42 | ??? |
| 43 | ~ |
| 44 | ??? |
| 45 | ??? |
| 46 | up arrow |
| 47 | right arrow |
| 50 | down arrow |
| 51 | left arrow |
| 52 | \ |
| 53 | [ |
| 54 | ] |
| 55 | { |
| 56 | } |
| 57 | ??? |
| 60 | _ |
| 61 | ??? |
| 62 | \| |
| 63 | ??? |
| 64 | ??? |
| 65 | ??? |
| 66 | ` accent |
| 67 | ^ accent |
| 70 | ??? |
| 71 | block? |
| 72 | backspace |
| 73 | subscript |
| 74 | ??? |
| 75 | ??? |
| 76 | ??? |
| 77 | superscript |

For the second character set, the *subscript* and *superscript* characters are modal, like the shift characters.
They stay in effect until the opposite one is used.

The *backspace* moves the beam back one character, the next character is drawn over the last.
The two accents, ` and ^, are drawn over the character before them, and the beam stays where it was:
a, \`, b puts the accent over the a and the b in the next place.
At the left edge, less than a character from x = 0, neither moves the beam back: a backspace leaves it
where it is, and an accent is drawn where the beam is and moves it on a place, as an ordinary character.

## A real example

This is fully functional **am1** assembler, try it.
```
Draw a triangle on the Type 340
#include <TYPE340/type340defs.ah>

// Remember, range is only 7 bits, 0-127
100/
top, lio [prog
    dla
    jmp .

// Begins in parameter mode
prog, scale(1) intensity(4) next(point)
    y(0d512) next(point)
    x(0d512) show next(vector)
    visible up deltay(0d109) right deltax(0d63)
    visible down deltay(0d109) right deltax(0d63)
    visible deltay(0) left deltax(0d126) end
    next(subroutine)
    jump prog

start top
```
Note that it takes exactly 2 PDP-1 instructions to set up and start the display.
It then just spins, the display itself continually redraws the triangle with no program interaction.
