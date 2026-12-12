# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?=
INC= -I../src/common -I../src/pdp1 -ILib
CFLAGS += $(INC) -fPIC
files := $(wildcard *.c)

%.so:%.o
	$(CC) $(CFLAGS) -shared $< -o $@
%.o:%.c iotHandler.h ../src/pdp1/dynamicIots.h ../src/pdp1/pdp1.h ../src/pdp1/ad1intf.h
	$(CC) $(CFLAGS) -c $< -o $@

all: dist $(files:.c=.so)

dist:
	./install.sh
clean:
	@rm *.o *.so 2>/dev/null || true
	./cleanall.sh
