# Makefile - c1, the C cross compiler for the PDP-1.
#
# Builds out of tree when run from a build directory with SRCDIR naming
# this directory.
# The generated parser and lexer and the objects then stay out of the
# source tree:
#     make -f <this dir>/Makefile SRCDIR=<this dir>
# Run in this directory, it builds here.
#
# c1 finds its headers, library, run-time sources and the Usr tree's
# packages under SRCDIR.
# It runs am1 from the PATH and takes am1's includes from the installed
# /opt/pidp1-mods/Am1Includes.
# AM1 and AM1INCLUDE override those two.
# These places are built into c1, so build again after moving this
# directory.
#
# DEVELOPER=1 adds the developer options (each pass's -fno- switch, the
# dumps, the host interpreter and the test controls).

SRCDIR ?= .
DEVELOPER ?= 0
VPATH = $(SRCDIR)
AM1 ?= am1
AM1INCLUDE ?= /opt/pidp1-mods/Am1Includes

CC = gcc
CFLAGS = -std=gnu11 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-format-truncation -I. -I$(SRCDIR)
DEFS = -DC1_INCLUDE_DIR=\"$(abspath $(SRCDIR))/Include\" \
       -DC1_RUNTIME_DIR=\"$(abspath $(SRCDIR))/Runtime\" \
       -DC1_LIBRARY_DIR=\"$(abspath $(SRCDIR))/Lib\" \
       -DC1_USR_DIR=\"$(abspath $(SRCDIR))/Usr\" \
       -DC1_AM1=\"$(AM1)\" -DC1_AM1_INCLUDE=\"$(AM1INCLUDE)\"
ifeq ($(DEVELOPER),1)
DEFS += -DC1_DEVELOPER
endif
LEX = flex
YACC = bison

OBJS = c1.o am1unit.o check.o tree.o types.o symbols.o diag.o targetarith.o targetfloat.o fiodec.o t340lit.o \
       callgraph.o negzero.o layout.o banks.o overlays.o devices.o gen.o emit.o ir.o dataflow.o frames.o \
       opt.o loops.o interp.o inline.o pfsplit.o factor.o rtmap.o sizes.o y.tab.o lex.yy.o
HEADERS = am1unit.h check.h dataflow.h diag.h emit.h factor.h fiodec.h frames.h gen.h interp.h ir.h loops.h opt.h \
       sizes.h symbols.h t340lit.h targetarith.h tree.h types.h c1.h

c1: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

install: c1
	cp c1 ../../bin
	strip ../../bin/c1

y.tab.c y.tab.h: grammar.y
	$(YACC) -Wall -Wno-yacc -d -o y.tab.c $<

lex.yy.c: lexer.l y.tab.h
	$(LEX) -o $@ $<

# The generated sources are not held to the warnings c1's sources are.
y.tab.o: y.tab.c $(HEADERS)
	$(CC) $(CFLAGS) -Wno-unused-function -c y.tab.c

lex.yy.o: lex.yy.c y.tab.h $(HEADERS)
	$(CC) $(CFLAGS) -Wno-unused-function -c lex.yy.c

c1.o: c1.c $(HEADERS)
	$(CC) $(CFLAGS) $(DEFS) -c $<

%.o: %.c $(HEADERS) y.tab.h
	$(CC) $(CFLAGS) -c $<

clean:
	rm -f c1 $(OBJS) y.tab.c y.tab.h lex.yy.c y.output >/dev/null 2>&1
	cd Samples; make clean

.PHONY: clean
