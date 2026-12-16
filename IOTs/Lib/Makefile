# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?= -O3
INC= -I../../src/common -I../../src/pdp1 -I.. -I../Lib
CFLAGS += $(INC) -fPIC

install: iotLogger.o asciitoflex.o flextoascii.o filenames.o display.o writeBehind.o

iotLogger.o: iotLogger.c iotLogger.h
	$(CC) $(CFLAGS) -c iotLogger.c

flextoascii.o: flextoascii.c flexlib.h
	$(CC) $(CFLAGS) -c flextoascii.c

asciitoflex.o: asciitoflex.c flexlib.h
	$(CC) $(CFLAGS) -c asciitoflex.c

filenames.o: filenames.c ../../src/pdp1/pdp1.h ../../src/pdp1/ad1intf.h
	$(CC) $(CFLAGS) -c filenames.c

display.o: display.c
	$(CC) $(CFLAGS) -c display.c

# The drum's and the microtape's write-behind queue (27-Sep-2026).
writeBehind.o: writeBehind.c writeBehind.h
	$(CC) $(CFLAGS) -c writeBehind.c

clean:
	@rm *.o 2>/dev/null || true
