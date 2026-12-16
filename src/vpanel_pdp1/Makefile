# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = cc
endif
CFLAGS ?= -O3
CFLAGS += -I../common

# Every file main.c and common.c include, from gcc -MM -I../common main.c ../common/common.c.
DEPS = elements.inc art/panelart.inc art/pdp1art.inc ../common/common.h ../common/panel_pidp1.h

panel_pdp1: main.c ../common/common.c $(DEPS)
	$(CC) $(CFLAGS) -o $@ main.c ../common/common.c -lSDL2 -lSDL2_image
