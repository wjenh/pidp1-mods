# Makefile - bliss, the BLISS-18 compiler for the PDP-1.
#
# make -f <this dir>/Makefile SRCDIR=<this dir>
# or run in this directory.
#
# bliss finds its run-time library in SRCDIR's Lib and runs c1 from the PATH.
# C1 overrides that.
# Both are built into bliss, so build again after moving this directory.
# When it runs, the environment variables BLISS_LIB and BLISS_C1 override them.
#
# SANITIZE=1 builds with gcc's address and undefined behavior checks.

INSTDIR = /opt/pidp1-mods/bin
USRDIR = /usr/local/bin

SRCDIR ?= .
SANITIZE ?= 0
C1 ?= c1
VPATH = $(SRCDIR)

CC = gcc
CFLAGS = -std=gnu11 -O2 -g -Wall -Wextra -I$(SRCDIR)
ifeq ($(SANITIZE),1)
CFLAGS += -O1 -fsanitize=address,undefined -fno-sanitize-recover=all
endif

DEFS = -DBLISS_LIB_DIR=\"$(abspath $(SRCDIR))/Lib\" -DBLISS_C1_NAME=\"$(C1)\"

OBJS = bliss.o chars.o condition.o console.o constant.o cwrite.o declare.o diag.o direct.o lex.o lexfunc.o lower.o \
    machine.o macro.o memory.o parse.o preset.o psect.o sequence.o source.o structure.o symbols.o tree.o
HEADERS = bliss.h chars.h condition.h console.h constant.h cwrite.h declare.h diag.h direct.h lex.h lexfunc.h lower.h \
    machine.h macro.h memory.h parse.h preset.h psect.h sequence.h source.h structure.h symbols.h tree.h

bliss: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

%.o: %.c $(HEADERS)
	$(CC) $(CFLAGS) $(DEFS) -c $<

install: bliss
	cp bliss $(INSTDIR)
	strip $(INSTDIR)/bliss
	sudo ln -s $(INSTDIR)/bliss $(USRDIR)

uninstall:
	@rm $(INSTDIR)/bliss
	sudo rm $(USRDIR)/bliss

clean:
	rm -f bliss $(OBJS)
	cd $(SRCDIR)/Samples; $(MAKE) clean

.PHONY: clean install
