# The IBM 1301 disk: IOT_10, with IOT_36 and IOT_46 its aliases.
# The Philco READ display system, which shares devices 36 and 46, is linked into IOT_10.so
# from ../PhilcoREAD.
# ROOT is the pidp1-mods directory.
ROOT ?= ../..
READ= $(ROOT)/IOTs/PhilcoREAD
INC= -I. -I$(ROOT)/src/common -I$(ROOT)/src/pdp1 -I$(ROOT)/IOTs -I$(ROOT)/IOTs/Lib -I$(READ)
HDRS= $(ROOT)/IOTs/iotHandler.h $(ROOT)/src/pdp1/dynamicIots.h $(ROOT)/src/pdp1/pdp1.h \
    $(ROOT)/src/pdp1/ad1intf.h $(ROOT)/IOTs/Lib/iotLogger.h

all: IOT_10.so IOT_36.so IOT_46.so

IOT_10.o: IOT_10.c ibm1301image.h $(READ)/read.h $(HDRS) $(ROOT)/src/pdp1/highSpeedChannels.h $(ROOT)/src/pdp1/configuration.h
	gcc $(INC) -O3 -Wall -fPIC -c $< -o $@

read.o: $(READ)/read.c $(READ)/read.h $(READ)/readglyphs.h $(ROOT)/src/pdp1/dynamicIots.h \
    $(ROOT)/src/pdp1/pdp1.h $(ROOT)/src/pdp1/configuration.h
	gcc $(INC) -O3 -Wall -fPIC -c $< -o $@

%.o: %.c $(HDRS)
	gcc $(INC) -O3 -Wall -fPIC -c $< -o $@

# The logger is compiled here, so a build never writes into IOTs/Lib.
iotLogger.o: $(ROOT)/IOTs/Lib/iotLogger.c $(ROOT)/IOTs/Lib/iotLogger.h
	gcc $(INC) -O3 -fPIC -c $< -o $@

IOT_10.so: IOT_10.o read.o iotLogger.o
	gcc -shared IOT_10.o read.o iotLogger.o -o $@

%.so: %.o iotLogger.o
	gcc -shared $< iotLogger.o -o $@

install: all
	cp IOT_10.so IOT_36.so IOT_46.so ..

clean:
	@rm -f *.o *.so
