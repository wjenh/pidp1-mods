# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?= -g -Wall
CFLAGS += -I../../src/common

all: mtp fstool asr33tape dsk1301

install: mtp fstool asr33tape dsk1301
	cp mtp ../../bin/mtp
# NO_STRIP keeps the symbols for a build that ships its own debug information.
ifndef NO_STRIP
	strip ../../bin/mtp
endif
	cp fstool ../../bin/fstool
# NO_STRIP keeps the symbols for a build that ships its own debug information.
ifndef NO_STRIP
	strip ../../bin/fstool
endif
	cp asr33tape ../../bin/asr33tape
# NO_STRIP keeps the symbols for a build that ships its own debug information.
ifndef NO_STRIP
	strip ../../bin/asr33tape
endif
	cp dsk1301 ../../bin/dsk1301
# NO_STRIP keeps the symbols for a build that ships its own debug information.
ifndef NO_STRIP
	strip ../../bin/dsk1301
endif

mtp: mtp.c
	$(CC) $(CFLAGS) mtp.c -o mtp

fstool: fstool.c
	$(CC) $(CFLAGS) fstool.c -o fstool

asr33tape: asr33tape.c
	$(CC) $(CFLAGS) asr33tape.c -o asr33tape

# dsk1301 shares the image layout with the IBM 1301 disk IOT.
dsk1301: dsk1301.c ../../IOTs/IBM1301Disk/ibm1301image.h
	$(CC) $(CFLAGS) -I../../IOTs/IBM1301Disk dsk1301.c -o dsk1301

clean:
	@rm mtp fstool asr33tape dsk1301 *.o 2>/dev/null || true
