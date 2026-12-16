Some BSD games for the PDP-1

These games are from the FreeBSD, NetBSD and OpenBSD sources, compiled by c1 through its bsd
package with their sources unchanged.
Each one plays on a DCS2 console, a telnet client's VT100-style terminal.

- worm, a worm that grows as it eats numbers.
- worms, worms that wander the screen.
- rain, raindrops on the screen.
- tetris, the falling-blocks game which keeps its high scores in the host file .tetris.scores.
- monop, Monopoly for up to nine players, which saves and restores a game in a host file.

Rogue, in the Rogue subdirectory, is BSD rogue ported to the PDP-1.
It is built with c1's curses package rather than the bsd package, and its sources have the
port's changes.
rogue340 is the same game drawn on the Type 340 display, its keys still come from the telnet client.
Rogue/README describes both.

Building them

Type:
make

Make builds worm.rim, worms.rim and rain.rim here, tetris.rim and monop.rim in their
subdirectories, and rogue.rim and rogue340.rim with their .ovl overlay files in Rogue.
Make clean removes every tape and am1 file that was created.

The Makefiles take c1 from the PATH, and the bsd package's headers from
/opt/pidp1-mods/Tools/C1/Usr/include/bsd.
To use another c1 or another location for the headers:
make CC=/path/to/c1 BSDINC=/path/to/Usr/include/bsd

The pragma files

A BSD program's sources have no #pragma lines.
The pragmas each game needs are in a separate file, named first on c1's command line:

- wormpragmas.c, all free memory for worm's heap.
- wormspragmas.c, a heap of 3,000 words for worms.
- rainpragmas.c, #pragma args, so rain prompts for its options, such as -d for the delay.
- tetris/0pragmas.c, the host files opened binary for the scores.
- monop/0pragmas.c, the host files for a saved game.

UsingC1Packages.md describes the bsd package and its pragma files.
