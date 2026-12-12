# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = cc
endif
CFLAGS ?=
CFLAGS += -I../common

# Every file tapevis.c and common.c include, from gcc -MM -I../common tapevis.c ../common/common.c.
DEPS = ../common/common.h ../common/args.h

all: tapevis

tapevis: tapevis.c ../common/common.c $(DEPS)
	$(CC) $(CFLAGS) -o $@ tapevis.c ../common/common.c `sdl2-config --cflags --libs`
