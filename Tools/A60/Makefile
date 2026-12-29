# Makefile - a60, the ALGOL 60 compiler for the PDP-1.
#
# make -f <this dir>/Makefile SRCDIR=<this dir>
# or run in this directory.
#
# a60 finds its runtime library in SRCDIR's Lib and its own included files in
# SRCDIR's Include and runs c1 from the PATH.
# C1 overrides that.
# For -linux it runs gcc from the PATH and GCC overrides that.
# For -where it runs am1 from the PATH also with am1's includes from the
# installed /opt/pidp1-mods/Am1Includes.
# AM1 and AM1INCLUDE override those two.
# All are built into a60, so build again after moving this directory.
#
# SANITIZE=1 builds with gcc's address and undefined behavior checks.

SRCDIR ?= .
SANITIZE ?= 0
C1 ?= c1
GCC ?= gcc
AM1 ?= am1
AM1INCLUDE ?= /opt/pidp1-mods/Am1Includes
VPATH = $(SRCDIR)

CC = gcc
CFLAGS = -std=gnu11 -O2 -g -Wall -Wextra -I$(SRCDIR)
ifeq ($(SANITIZE),1)
CFLAGS += -O1 -fsanitize=address,undefined -fno-sanitize-recover=all
endif

DEFS = -DA60_LIB_DIR=\"$(abspath $(SRCDIR))/Lib\" \
    -DA60_INCLUDE_DIR=\"$(abspath $(SRCDIR))/Include\" -DA60_C1_NAME=\"$(C1)\" \
    -DA60_GCC_NAME=\"$(GCC)\" \
    -DA60_AM1_NAME=\"$(AM1)\" -DA60_AM1_INCLUDE_DIR=\"$(AM1INCLUDE)\"

OBJS = a60.o analyze.o check.o cwrite.o devices.o diag.o format.o lex.o memory.o parse.o source.o symbols.o tree.o where.o
HEADERS = a60.h analyze.h check.h cwrite.h devices.h diag.h format.h lex.h memory.h parse.h source.h symbols.h tree.h where.h

a60: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) -lm

install: a60
	cp a60 ../../bin
	strip ../../bin/a60

%.o: %.c $(HEADERS)
	$(CC) $(CFLAGS) $(DEFS) -c $<

clean:
	rm -f a60 $(OBJS)
	cd $(SRCDIR)/Samples; $(MAKE) clean

.PHONY: clean install
