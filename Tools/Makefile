# The tools that have no directory of their own, plus the tool directories that
# install.sh expects to be built by "make -C Tools install".
#
# adb6037 deleted the previous version of this file in 2022 but left install.sh
# calling "make -C Tools install", so pdp1audio, mactoam1 and disassemble have
# been silently missing from every install since: with no makefile here make
# fails, install.sh carries on, and only the /usr/local/bin links appear.

# Environment CC/CFLAGS win, the ?= defaults are for a bare source build, and
# what this directory requires is appended. See src/pdp1/Makefile.
CC ?= cc
CFLAGS ?= -O2 -g -Wall -Wextra
CFLAGS += -I../src/common

all: pdp1audio tools

pdp1audio: pdp1audio.c ../src/common/common.c
	$(CC) $(CFLAGS) $^ -o $@

# no makefile of their own needed beyond their directory's default target
tools:
	cd MtoA && $(MAKE) install
	cd Disassembler && $(MAKE) install
	cd Docviewer && $(MAKE) install

install: pdp1audio tools
	cp pdp1audio ../bin
# NO_STRIP keeps the symbols for a build that ships its own debug information.
ifndef NO_STRIP
	strip ../bin/pdp1audio
endif

clean:
	rm -f *.o pdp1audio
	cd MtoA && $(MAKE) clean
	cd Disassembler && $(MAKE) clean
	cd Docviewer && $(MAKE) clean
