# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?= -O3
INC= -I../../src/common -I../../src/pdp1 -I.. -I../Lib
CFLAGS += $(INC) -fPIC

%.o:%.c ../iotHandler.h ../../src/pdp1/dynamicIots.h ../../src/pdp1/pdp1.h ../../src/pdp1/ad1intf.h ../Lib/iotLogger.h ../Lib/flexlib.h ../../src/pdp1/configuration.h
	$(CC) $(CFLAGS) -c $< -o $@
%.so:%.o ../Lib/iotLogger.o ../Lib/flextoascii.o ../Lib/filenames.o
	$(CC) $(CFLAGS) -shared $< ../Lib/iotLogger.o ../Lib/flextoascii.o ../Lib/filenames.o -o $@

install: IOT_45.so
	cp *.so ..

clean:
	@rm *.o *.so 2>/dev/null || true


# Lib's objects are built by its own Makefile, which knows their headers.
../Lib/%.o: FORCE
	$(MAKE) -C ../Lib $*.o

FORCE:
