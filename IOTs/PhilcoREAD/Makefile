# The Philco READ display system. read.c is compiled into IOT_10.so by ../IBM1301Disk's
# Makefile, since READ shares devices 36 and 46 with the 131D channel. This builds IOT_37, rkb,
# an alias to IOT 10.
# ROOT is the pidp1-mods directory.
ROOT ?= ../..
INC= -I. -I$(ROOT)/src/common -I$(ROOT)/src/pdp1 -I$(ROOT)/IOTs -I$(ROOT)/IOTs/Lib
HDRS= $(ROOT)/IOTs/iotHandler.h $(ROOT)/src/pdp1/dynamicIots.h $(ROOT)/src/pdp1/pdp1.h \
    $(ROOT)/src/pdp1/ad1intf.h

all: IOT_37.so

IOT_37.o: IOT_37.c $(HDRS)
	gcc $(INC) -O3 -Wall -fPIC -c $< -o $@

IOT_37.so: IOT_37.o
	gcc -shared $< -o $@

install: all
	cp IOT_37.so ..

clean:
	@rm -f *.o *.so
