# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?= -O0 -g

# drumlist compiles ovlload's .ovl reader straight in, as ovlload does, so that no
# object file is left in either directory.
UTILLIBS=../UtilLibs
CFLAGS += -I../../src/common -I$(UTILLIBS)

all: drumupdater drumlist

install: drumupdater drumlist
	cp drumupdater ../../bin
	cp drumlist ../../bin
# NO_STRIP keeps the symbols for a build that ships its own debug information.
ifndef NO_STRIP
	strip ../../bin/drumupdater
	strip ../../bin/drumlist
endif

drumupdater: drumupdater.c
	$(CC) $(CFLAGS) drumupdater.c -o drumupdater

drumlist: drumlist.c $(UTILLIBS)/ovlfile.c $(UTILLIBS)/ovlfile.h
	$(CC) $(CFLAGS) drumlist.c $(UTILLIBS)/ovlfile.c -o drumlist

clean:
	@rm *.o drumupdater drumlist 2>/dev/null || true
