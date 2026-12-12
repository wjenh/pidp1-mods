# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?= -w -O3

SRC=main.c p7.c ptape.c typewriter.c ../common/common.c checkConfig.c \
	../common/logger.c
INC=-I../common
CFLAGS += $(INC)
LIBS=-lSDL2_ttf

all: pdp1_periph pdp1_periphES

pdp1_periph: $(SRC) glad/glad.o
	$(CC) $(CFLAGS) -o $@ $^ -lm -ldl -lpthread `sdl2-config --cflags --libs` $(LIBS)
pdp1_periphES: $(SRC) glad/glad.o
	$(CC) $(CFLAGS) -DGLES -o $@ $^ -lm -ldl -lpthread `sdl2-config --cflags --libs` $(LIBS)

# glad's loader is generated code; its warnings are not ours to fix. Without
# this rule the implicit one would compile it with the same warnings as the
# hand-written sources.
glad/glad.o: glad/glad.c
	$(CC) $(CFLAGS) -w -c -o $@ $<
