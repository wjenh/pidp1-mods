# Builds libpdp1display.a, the PDP-1's displays for C programs built by gcc on Linux.
#
# ROOT is the top of the pidp1-mods tree, its display code and c1 headers are used directly.
# A program is compiled with -Iinclude and linked with libpdp1display.a -lm -lpthread.

ROOT = ../..
CC = gcc
CFLAGS = -O2 -Wall -Wextra

# The names a program can use.
# The library's other global names are given a prefix, so that a program can have a display()
# or any other function with one of those names.
PUBLIC = ^(pdp1_|pen_aperture$$|t33_|t340_|findPen$$|trackPen$$|trackingParameters$$|targetCross$$)

EMU = $(ROOT)/src/pdp1
C1 = $(ROOT)/Tools/C1
TYPE30 = $(C1)/Usr/lib/type30
TYPE340 = $(ROOT)/IOTs/Type340Display
GLYPHTABLE = $(ROOT)/Am1Includes/SYMGEN/ascchars.ac
GLYPHS = 96

INC = -Iinclude
EMUINC = -I$(EMU) -I$(ROOT)/src/common

HEADERS = include/pdp1/type30.h include/pdp1/type340.h include/pdp1/lightpen.h include/type30/type30utils.h
OBJS = connection.o type30.o type33.o type340.o emulator.o display.o lpPredictor.o dpyConvert.o \
	type340emu.o text340.o findPen.o trackPen.o targetCross.o

all: libpdp1display.a

libpdp1display.a: $(addprefix build/,$(OBJS)) Makefile
	rm -rf $@ build/members
	mkdir -p build/members
	nm -g --defined-only $(addprefix build/,$(OBJS)) | awk 'NF == 3 { print $$3 }' | sort -u | \
	    awk '!/$(PUBLIC)/ { print $$1, "_pdp1_" $$1 }' >build/private.names
	for f in $(OBJS); do \
	    objcopy --redefine-syms=build/private.names build/$$f build/members/$$f || exit 1; \
	done
	ar rcs $@ $(addprefix build/members/,$(OBJS))

# c1's headers, copied so that the directory they are in, which has c1's <stdio.h>, is never on
# gcc's path.
include/pdp1/%.h: $(C1)/Include/pdp1/%.h
	cp $< $@

include/type30/%.h: $(C1)/Usr/include/type30/%.h
	mkdir -p include/type30
	cp $< $@

build/%.o: %.c hostDisplay.h include/pdp1/host.h $(HEADERS) | build
	$(CC) $(CFLAGS) $(INC) $(EMUINC) -c $< -o $@

# The Type 33's glyphs are two octal words a line in am1's table, which has 96.
build/type33.o: INC += -Ibuild
build/type33.o: build/glyphs.h

build/type340.o: EMUINC += -I$(TYPE340)
build/type340.o: $(TYPE340)/type340emu.h $(EMU)/pdp1.h $(EMU)/highSpeedChannels.h

build/glyphs.h: $(GLYPHTABLE) Makefile | build
	LC_ALL=C sed -n 's|^ *\([0-7]\{6\}\); *\([0-7]\{6\}\).*|    { 0\1, 0\2 },|p' $< >$@.new
	test `wc -l <$@.new` -eq $(GLYPHS) || { echo "$< does not have $(GLYPHS) glyphs" >&2; exit 1; }
	mv $@.new $@

build/display.o: $(EMU)/display.c $(EMU)/display.h $(EMU)/lpPredictor.h $(EMU)/configuration.h | build
	$(CC) $(CFLAGS) $(EMUINC) -c $< -o $@

build/lpPredictor.o: $(EMU)/lpPredictor.c $(EMU)/lpPredictor.h | build
	$(CC) $(CFLAGS) $(EMUINC) -c $< -o $@

# -w, since this file's warnings belong to the emulator's build.
build/type340emu.o: $(TYPE340)/type340emu.c $(TYPE340)/type340emu.h $(EMU)/pdp1.h $(EMU)/highSpeedChannels.h | build
	$(CC) $(CFLAGS) -w $(EMUINC) -I$(ROOT)/IOTs/Lib -c $< -o $@

# t340_text, which c1's library has.
build/text340.o: $(C1)/Lib/type340.c $(HEADERS) | build
	$(CC) $(CFLAGS) $(INC) -c $< -o $@

build/dpyConvert.o: $(ROOT)/IOTs/Lib/display.c | build
	$(CC) $(CFLAGS) -c $< -o $@

# c1 compiles __dpy itself, so its sources do not include a header for it.
build/findPen.o build/trackPen.o build/targetCross.o: build/%.o: $(TYPE30)/%.c include/pdp1/host.h $(HEADERS) | build
	$(CC) $(CFLAGS) $(INC) -include pdp1/host.h -c $< -o $@

build:
	mkdir -p build

clean:
	rm -rf build libpdp1display.a $(HEADERS) include/type30

.PHONY: all clean
