Some BSD games for the PDP-1

These games are from the FreeBSD, NetBSD and OpenBSD sources, compiled by c1 with its bsd
package and with their sources unchanged.
Each one plays on a DCS2 console, a telnet client's VT100-style terminal.

- worm, a worm that grows as it eats numbers.
- worms, worms that wander the screen.
- rain, raindrops on the screen.
- tetris, the falling-blocks game which keeps its high scores in the host file .tetris.scores.
- monop, Monopoly for up to nine players, which saves and restores a game in a host file.
- battlestar, an adventure aboard a battlestar under attack, which saves a game in a host file.

Building them

Type:
make

Make builds worm.rim, worms.rim and rain.rim here, and tetris.rim, monop.rim and battlestar.rim in
their subdirectories.
Make clean removes every tape and am1 file that was created.

The Makefiles take c1 from the PATH and the bsd package's headers from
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
- battlestar/0pragmas.c, the host files opened binary for a saved game, #pragma args for a restore,
  and #pragma drumtext, which keeps the rooms' text on the drum.

UsingC1Packages.md describes the bsd package and its pragma files.

Playing battlestar

The rooms' text, about 30,000 words, does not fit in memory with the game so it is kept on the drum.
battlestar.ovl holds the text and goes with battlestar.rim.
ovlload battlestar.ovl puts the text on the drum and loads the tape.
fastload battlestar.rim, or ad1's load battlestar.rim, does the same when battlestar.ovl is in the
same directory.

At each start battlestar prompts for its command line.
An empty line starts a new game.
The save command writes the game to a host file, .Bstar unless another name is typed.
battlestar -r restores the game from .Bstar, and battlestar -r NAME restores it from NAME.
At each start battlestar opens the BSD score log, /var/games/battlestar.log, on the host, to append
each game's rating.
Create it if it doesn't exist.
If the host can't open that file, battlestar warns once and continues.
