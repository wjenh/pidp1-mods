/* 0pragmas.c - c1's pragmas for battlestar, whose sources are not changed.
   Its name puts it first in *.c, and the Makefile names it first, so c1
   compiles it first.
   battlestar saves and restores a game in a host file, its ints written as
   chars by fwrite through a text-mode fopen, so every host file is opened
   binary, which keeps each char's 9th bit. */

#pragma device(ufs(binary))

/* A saved game is restored only from the command line, battlestar -r FILE,
   so the command line is read at each start. An empty line starts a new
   game. */

#pragma args

/* The rooms' names and descriptions, some 30,000 words of text, do not fit
   in memory with the rest of the game, so they are kept on the drum and
   each is fetched as a room is shown. */

#pragma drumtext(room.name, room.desc)

/* A restart without a reload must play as a fresh load. The game writes
   over the rooms' objects and eight initialized globals, and a new game
   sets only the objects' start rooms, so bsfresh, called before main at
   every start, puts them back: every room's objects cleared, each by one
   memset, since each lies between its room's links and the next room's
   name, and the globals set to their initializers' values (120 is
   fly.c's for ourclock). A restore rewrites them all again. fly.c's file
   statics dr, dc and cross cannot be reached from here, and carry over as
   they do between two flights in one game. */

#include <string.h>
#include "extern.h"

static void bsfresh(void);

#pragma atstart(bsfresh)

static void
bsfresh(void)
{
    int i;

    for (i = 0; i <= NUMOFROOMS; i++) {
        memset(dayfile[i].objects, 0, sizeof dayfile[i].objects);
        memset(nightfile[i].objects, 0, sizeof nightfile[i].objects);
    }
    WEIGHT = MAXWEIGHT;
    CUMBER = MAXCUMBER;
    ourclock = 120;
    win = 1;
    matchcount = 20;
    followgod = -1;
    followfight = -1;
    verbose = 0;
}
