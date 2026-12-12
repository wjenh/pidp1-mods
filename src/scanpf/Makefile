# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = cc
endif
CFLAGS ?= -O3
INC=-I../common
CFLAGS += $(INC)
LIBS=-lpthread -lm

all: scanpf

scanpf: main.c ../common/common.c
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)

clean:
	@rm -f scanpf 2>/dev/null || true

.PHONY: all clean
