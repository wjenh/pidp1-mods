# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?= -O2 -Wall

install: mkmicrotape
# NO_STRIP keeps the symbols for a build that ships its own debug information.
ifndef NO_STRIP
	strip mkmicrotape
endif
	cp mkmicrotape ../../bin

mkmicrotape: mkmicrotape.c transport555.c transport555.h
	$(CC) $(CFLAGS) -o $@ mkmicrotape.c transport555.c

clean:
	@rm -f *.o *.so mkmicrotape 2>/dev/null || true
