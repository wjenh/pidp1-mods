# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?= -Wall -Wextra -O2
CFLAGS += -std=c99 -I../common
TARGET3=pdp1_usb_monitor
SOURCE3=pdp1_usb_monitor.c
LIBS=-ludev

all: $(TARGET) $(TARGET2) $(TARGET3)

$(TARGET3): $(SOURCE3)
	$(CC) $(CFLAGS) -o $(TARGET3) $(SOURCE3)

clean:
	rm -f $(TARGET) $(TARGET2) $(TARGET3)

#install: $(TARGET3)
#	sudo cp $(TARGET3) /usr/local/bin/
#	sudo chmod +x /usr/local/bin/$(TARGET3)

#.PHONY: all clean install
