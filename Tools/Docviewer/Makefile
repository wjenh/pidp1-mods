# Environment CC/CFLAGS win, the ?= defaults are for a bare source build.
# See src/pdp1/Makefile.
CC ?= cc
CFLAGS ?= -O2 -g -Wall -Wextra

all: docviewer

docviewer: docviewer.c
	$(CC) $(CFLAGS) -o docviewer docviewer.c

install: docviewer
	cp docviewer ../../bin/docviewer
# NO_STRIP keeps the symbols for a build that ships its own debug information.
ifndef NO_STRIP
	strip ../../bin/docviewer
endif

clean:
	@rm docviewer 2>/dev/null || true
