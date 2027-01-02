# Makefile - snobol, SNOBOL4 for the PDP-1 and for Linux.
#
# make            builds the Linux command and both tapes
# make snobol     builds the Linux command only, which needs only gcc
# make tapes      builds snobol.rim and snobolg.rim, the standard and the larger build for the PDP-1
# make install    builds everything, then puts the command in bin and the tapes in tapes
# make clean      removes what was built here
#
# make -f <this dir>/Makefile SRCDIR=<this dir>
# builds in the current directory and leaves the source directory clean.
#
# c1 is run from the PATH, and C1 overrides that.
# BINDIR and TAPEDIR override where install puts things.

SRCDIR ?= .
C1 ?= c1
C1FLAGS = -O -size
BINDIR ?= $(SRCDIR)/../../bin
TAPEDIR ?= $(SRCDIR)/../../tapes
VPATH = $(SRCDIR)

CC = gcc
CFLAGS = -O2 -std=c99 -Wall -Wextra

SOURCES = main.c tables.c heap.c names.c text.c real.c compile.c run.c pattern.c match.c define.c function.c \
       trace.c dump.c units.c error.c
# The listing of compiled code is in the Linux command only.
OBJS = $(SOURCES:.c=.o) listing.o
TAPESOURCES = $(SOURCES:%=$(SRCDIR)/%)

all: snobol tapes

snobol: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

%.o: %.c snobol.h
	$(CC) $(CFLAGS) -c $<

tapes: snobol.rim snobolg.rim

# standard.c and larger.c name the devices of each tape.
snobol.rim: $(SOURCES) standard.c snobol.h
	$(C1) $(C1FLAGS) -I $(SRCDIR) -o snobol $(TAPESOURCES) $(SRCDIR)/standard.c

snobolg.rim: $(SOURCES) larger.c snobol.h
	$(C1) $(C1FLAGS) -I $(SRCDIR) -o snobolg $(TAPESOURCES) $(SRCDIR)/larger.c

install: all
	cp snobol $(BINDIR)
	strip $(BINDIR)/snobol
	cp snobol.rim snobolg.rim $(TAPEDIR)

clean:
	rm -f snobol $(OBJS) snobol.rim snobolg.rim snobol.am1 snobolg.am1 >/dev/null 2>&1

.PHONY: all tapes install clean
