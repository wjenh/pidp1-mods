# Shared code.
# Each tool compiles what it uses from here from its own Makefile,
# so the tools need nothing built here
# "make" here compiles every file just as a check.
# The link client needs the emulator's ad1proto.h, the wire format.

# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?=
INC=-I../../src/pdp1
files := $(wildcard *.c)

%.o:%.c
	$(CC) $(CFLAGS) $(INC) -c $< -o $@

all: $(files:.c=.o)

clean:
	@rm -f *.o >/dev/null 2>&1
