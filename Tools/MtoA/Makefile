# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?= -O1 -g -Wall

all: mactoam1

install: mactoam1
	cp mactoam1 ../../bin/mactoam1
# NO_STRIP keeps the symbols for a build that ships its own debug information.
ifndef NO_STRIP
	strip ../../bin/mactoam1
endif

mactoam1: mactoam1.o m1engine.o
	$(CC) $(CFLAGS) -o mactoam1 mactoam1.o m1engine.o

mactoam1.o: mactoam1.c m1engine.h
	$(CC) $(CFLAGS) -c mactoam1.c

m1engine.o: m1engine.c m1engine.h
	$(CC) $(CFLAGS) -c m1engine.c

clean:
	@rm mactoam1 *.o 2>/dev/null || true
