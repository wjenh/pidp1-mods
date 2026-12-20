Rogue for the PDP-1

This is Tim Stoehr's rogue-clone, as NetBSD keeps it, compiled by c1 using its curses package.
It plays via DCS2 telnet on port 2030 with a VT100-style 80 by 24 terminal.
Be sure your telnet client supports VT100+ terminal protocol.

Rogue340 is the same game with output drawn on the Type 340 display instead, keystrokes still come from
the telnet port.

What's here:

  *.c, rogue.h   the game, with the PDP-1 port's changes conditionalized with  __PDP1__,
                 each marked "PDP-1 port"
  nested.c       the pragmas naming the functions c1 puts each in an overlay of its own,
                 called from the other overlays by nested overlay calls
  Makefile       builds rogue.rim and rogue.ovl with c1 by make, and
                 rogue340.rim and rogue340.ovl by make rogue340.rim
  LICENSE        the licenses of the original sources

What make writes:

  rogue.rim      the program
  rogue.ovl      its drum overlays (73 or so of them!), which go with rogue.rim
  rogue.am1      c1's output for the same build, not needed except for general interest.
                 am1 rogue.am1 gives the same rogue.rim and rogue.ovl files.
  rogue340.rim   the Type 340 program
  rogue340.ovl   its overlays
  rogue340.am1   and its am1 source

Building

The game needs c1 with its curses packages.
With c1 on the PATH:

  make
  make rogue340.rim

A build gives multiple warnings and one note, these are not of concern and are suppressed with -w.

Running

1. Start pidp1.
2. Load rogue.rim using  pdp1central, ovlload, or fastload.
3. From a telnet client, connect to  <host> 2030

The game starts at once.
There is no command line, so no -s (scores) and no -S (seed).
Your name is Rogue.

Rogue340 runs the same way, with rogue340.rim and rogue340.ovl and the
Type 340 display window open.
Bold is drawn brighter, reverse as an underline, and the cursor as a dimmer underline.
@ is drawn as a blob, the 342 having no @.
A move shows within 1.3 seconds.
A changed 40-char row takes about 0.1 second,
and a full page such as the help about 4.6 seconds.

Keys

? gives the help, two pages.
The usual ones are:

  h j k l y u b n     move; shifted, run; ^ with a direction, a trap
  f F                 fight
  i I                 the pack inventory, one item
  , d                 pick up, drop
  e q r w W T P R z t eat, quaff, read, wield, wear, take off, put on,
                      remove, zap, throw
  > <                 stairs down, up
  s .                 search, rest
  c                   call (name) an object, up to 30 chars
  o                   options
  ^R ^P               redraw the screen, repeat the last message
  Esc                 cancel a command
  S                   save the game and stop; Q quit

^C shows "interrupt" and the game continues.

Files

The game's files are host files in the emulator's working directory.

  rogue.sav     The saved game.
                S asks for a name, rogue.sav by
                default, up to 30 chars. Disconnecting the telnet
                session also saves the game here, and so does each
                new level.
                It is not saved every 120 moves, as on Unix.
                A start with rogue.sav present restores it.
                Once that restored game ends, the save is removed, as on Unix.
  rogue.scr     The top scores.
                A game that ends with no gold does not get an entry, so it may be empty.
  rogue.screen  The screen, written by &.

What the port changes:

- The calls the PDP-1 lacks are handled under __PDP1__ (machdep.c, rogue.h).
- Signals. SIGQUIT is not caught.
  A lost connection raises SIGHUP, which saves the game as on Unix.
  The game goes into the save file that the next start restores, not into
  rogue.esave.
- For more heap space, the damage strings are shorter, 12 chars.
  The object name tables hold 36 chars per title.
  A called name is 30 chars, even for the Unix version.
- c1 compiles it with drum overlays to leave the recursion stack and
  the heap enough room.
- Defects in the original are fixed.
  Two file name buffers were overrun by a long name,
  the score table's shift wrote past its end, a pad copy wrote past its buffer,
  and &'s file wrote a row whose only char is in its first column as an empty line.
- A save file holds PDP-1 words, two chars each, so a save of an odd
  count of chars has one pad char at its end, which the restore handles.
  A save file of the original's layout is not compatible.
