# battlestar for the PDP-1, built by c1 through its bsd package with its BSD
# sources unchanged.
# The game plays on a DCS2 console and saves a game in a host file.
# Its rooms' text is kept on the drum, so the game needs its .ovl loaded
# with the tape.
# 0pragmas.c holds c1's pragmas and is named first on c1's command line.
# make writes battlestar.rim and battlestar.ovl.
# BSDINC names the bsd package's headers, which must be found before c1's.

CC = c1
CFLAGS =
BSDINC = /opt/pidp1-mods/Tools/C1/Usr/include/bsd
BSDFLAGS = -console dcs -I $(BSDINC) -lbsd

SRC = 0pragmas.c battlestar.c command1.c command2.c command3.c command4.c command5.c \
      command6.c command7.c init.c cypher.c getcom.c parse.c room.c save.c fly.c misc.c \
      globals.c dayfile.c nightfile.c dayobjs.c nightobjs.c words.c

battlestar.rim: $(SRC) extern.h pathnames.h
	$(CC) $(CFLAGS) $(BSDFLAGS) -o battlestar $(SRC)

clean:
	-rm -f *.am1 *.rim *.ovl >/dev/null 2>&1
