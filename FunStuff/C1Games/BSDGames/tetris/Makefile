# tetris for the PDP-1, built by c1 through its bsd package with its BSD
# sources unchanged.
# The game plays on a DCS2 console and keeps its high scores in a host file,
# .tetris.scores.
# 0pragmas.c holds c1's pragmas and is named first on c1's command line.
# make writes tetris.rim.
# BSDINC names the bsd package's headers, which must be found before c1's.

CC = c1
CFLAGS =
BSDINC = /opt/pidp1-mods/Tools/C1/Usr/include/bsd
BSDFLAGS = -console dcs -I $(BSDINC) -lbsd

SRC = 0pragmas.c input.c scores.c screen.c shapes.c tetris.c

tetris.rim: $(SRC) input.h scores.h screen.h tetris.h
	$(CC) $(CFLAGS) $(BSDFLAGS) -o tetris $(SRC)

clean:
	-rm -f *.am1 *.rim *.ovl >/dev/null 2>&1
