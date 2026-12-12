# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?= -O3
INC= -I../../src/common -I../../src/pdp1 -I.. -I../Lib
CFLAGS += $(INC) -fPIC
HDRS= ../iotHandler.h ../../src/pdp1/dynamicIots.h ../../src/pdp1/pdp1.h ../../src/pdp1/ad1intf.h ../../src/pdp1/configuration.h ../Lib/iotLogger.h ../Lib/writeBehind.h pngWrite.h

all: IOT_73.so

IOT_73.o: IOT_73.c $(HDRS)
	$(CC) $(CFLAGS) -c $< -o $@

pngWrite.o: pngWrite.c pngWrite.h
	$(CC) $(CFLAGS) -c $< -o $@

IOT_73.so: IOT_73.o pngWrite.o ../Lib/iotLogger.o ../Lib/writeBehind.o
	$(CC) $(CFLAGS) -shared IOT_73.o pngWrite.o ../Lib/iotLogger.o ../Lib/writeBehind.o -lz -lpthread -lm -o $@

install: all
	cp IOT_73.so ..

clean:
	@rm *.o *.so 2>/dev/null || true
