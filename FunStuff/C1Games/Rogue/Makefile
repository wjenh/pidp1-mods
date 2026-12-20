# rogue for the PDP-1, built by c1 with its curses package.
# The game runs on a DCS2 console, a telnet caller's VT100-style terminal.
# make writes rogue.rim, the program, and rogue.ovl, its drum overlays.
# make rogue340.rim writes rogue340.rim and rogue340.ovl, the same game
# drawn on the Type 340 by the curses340 package (CURSES_340).
# Its keys still come from the DCS2 caller.
# The curses340 pool of 2,500 words (CURSES340_POOL) holds the help page.
# nested.c names the functions that c1 puts each in a separate overlay,
# called from the other overlays by nested overlay calls.

CC = c1
CFLAGS = -O -w

SRC = nested.c hit.c inventory.c level.c machdep.c main.c message.c monster.c \
      move.c object.c pack.c play.c ring.c room.c save.c score.c throw.c \
      trap.c use.c zap.c

rogue.rim: $(SRC) rogue.h
	$(CC) $(CFLAGS) -console dcs -o rogue $(SRC)

rogue340.rim: $(SRC) rogue.h
	$(CC) $(CFLAGS) -console dcs -DCURSES_340 -DCURSES340_POOL=2500 -o rogue340 $(SRC)

clean:
	-rm -f *.am1 *.rim *.ovl >/dev/null 2>&1
