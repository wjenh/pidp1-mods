# monop for the PDP-1, built by c1 through its bsd package with its BSD
# sources unchanged.
# The game plays on a DCS2 console and saves a game in a host file.
# 0pragmas.c holds c1's pragmas and is named first on c1's command line.
# make writes monop.rim.
# BSDINC names the bsd package's headers, which must be found before c1's.

CC = c1
CFLAGS =
BSDINC = /opt/pidp1-mods/Tools/C1/Usr/include/bsd
BSDFLAGS = -console dcs -I $(BSDINC) -lbsd

SRC = 0pragmas.c cards.c execute.c getinp.c houses.c jail.c misc.c monop.c morg.c print.c \
      prop.c rent.c roll.c spec.c trade.c

monop.rim: $(SRC) deck.h monop.h
	$(CC) $(CFLAGS) $(BSDFLAGS) -o monop $(SRC)

clean:
	-rm -f *.am1 *.rim *.ovl >/dev/null 2>&1
