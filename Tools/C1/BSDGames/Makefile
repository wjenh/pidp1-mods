# The BSD games, built by c1 through its bsd package with their sources
# unchanged, and rogue, built using c1's curses package.
# Each game's pragmas are in a separate file named first on c1's command line.
# Every game plays on a DCS2 console, a telnet clients's VT100-style terminal.
# Make builds worm, worms and rain here, and tetris, monop and rogue in
# their subdirectories, rogue as both rogue and rogue340.
# BSDINC names the bsd package's headers, which must be found before c1's.
# The default is correct for a normal pidp1-mods install.

CC = c1
CFLAGS =
BSDINC = /opt/pidp1-mods/Tools/C1/Usr/include/bsd
BSDFLAGS = -console dcs -I $(BSDINC) -lbsd

all: worm.rim worms.rim rain.rim
	cd tetris; $(MAKE) CC='$(CC)' CFLAGS='$(CFLAGS)' BSDINC='$(BSDINC)'
	cd monop; $(MAKE) CC='$(CC)' CFLAGS='$(CFLAGS)' BSDINC='$(BSDINC)'
	cd Rogue; $(MAKE) CC='$(CC)' CFLAGS='$(CFLAGS)' rogue.rim rogue340.rim

worm.rim: wormpragmas.c worm.c
	$(CC) $(CFLAGS) $(BSDFLAGS) -o worm wormpragmas.c worm.c

worms.rim: wormspragmas.c worms.c
	$(CC) $(CFLAGS) $(BSDFLAGS) -o worms wormspragmas.c worms.c

rain.rim: rainpragmas.c rain.c
	$(CC) $(CFLAGS) $(BSDFLAGS) -o rain rainpragmas.c rain.c

clean:
	-rm -f *.am1 *.rim *.ovl >/dev/null 2>&1
	cd tetris; $(MAKE) clean
	cd monop; $(MAKE) clean
	cd Rogue; $(MAKE) clean
