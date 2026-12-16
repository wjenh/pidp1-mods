# Environment CC/CFLAGS win, which is what lets a packaging build's flags reach every
# compile and link; the defaults are what this directory has always used, and what it
# requires is appended with +=. See src/pdp1/Makefile.
ifeq ($(origin CC),default)
CC = gcc
endif
CFLAGS ?= -O3 -s
#BISONFLAGS=-Wcounterexamples
BISONFLAGS=
# Shared code is in UTILLIBS
# Am1 uses its Flexo converter, fastload uses the link client, the tape reader
# and the .ovl reader and drum writer
# Each into this directory, no object files are created there.
# The link's wire format is the emulator's ad1proto.h.
UTILLIBS=../UtilLibs
# pidp1_paths.h, the installed locations
COMMON=../../src/common

# Required include paths, appended so they survive an environment CFLAGS.
CFLAGS += -I$(UTILLIBS) -I$(COMMON)

OBJS=am1.o permsyms.def.o symtab.o lex.yy.o y.tab.o parsefns.o eval.o \
        maccodegen.o bincodegen.o listcodegen.o testcodegen.o listSymtab.o optimizer.o \
        optdecode.o optrefs.o optflow.o optreturn.o optroutine.o optcallgraph.o \
        optstrings.o optrules.o optreport.o optshare.o optregion.o opttransform.o \
        optvalue.o optpreserve.o optscratch.o optguess.o optspeed.o optrelayout.o optwindow.o \
        srccodegen.o ovlcodegen.o preprocess.o mapcodegen.o flexoConversion.o

# am1test is am1 built with AM1_TEST_SWITCHES defined, which also accepts the
# -O= modifiers that exist to test the optimizer; wordtable_check.sh and
# Tests/Symbols run it.
# Only am1.c and optimizer.c test the symbol, so only they are compiled twice.
# am1test is never installed.
TESTOBJS=$(filter-out am1.o optimizer.o,$(OBJS)) am1-test.o optimizer-test.o

all: am1 fastload

am1:    $(OBJS)
	$(CC) $(CFLAGS) -o am1 $^

am1test: $(TESTOBJS)
	$(CC) $(CFLAGS) -o am1test $^

fastload: fastload.c $(UTILLIBS)/tapeimage.c $(UTILLIBS)/tapeimage.h $(UTILLIBS)/ad1link.c \
	$(UTILLIBS)/ad1link.h $(UTILLIBS)/ad1proto.h $(UTILLIBS)/ovlfile.c $(UTILLIBS)/ovlfile.h
	$(CC) $(CFLAGS) fastload.c $(UTILLIBS)/tapeimage.c $(UTILLIBS)/ad1link.c $(UTILLIBS)/ovlfile.c -o fastload

clean:
	@rm -f *.o lex.yy.c y.tab.c y.tab.h permsyms.def.c am1 am1test fastload symtabgen cvtxldr \
	xldr.rim xldr.lst parser.output .y.tab.c.old .y.tab.h.old .lex.yy.c.old .permsyms.def.c.old

install: am1 fastload
	cp am1 ../../bin
	cp fastload ../../bin
# NO_STRIP keeps the symbols for a build that ships its own debug information.
ifndef NO_STRIP
	strip ../../bin/am1
	strip ../../bin/fastload
endif

permsyms.def.o: permsyms.def.c
	$(CC) $(CFLAGS) -c permsyms.def.c

lex.yy.o: lex.yy.c y.tab.h lexfuncs.c preprocess.h $(UTILLIBS)/flexoConversion.h
	$(CC) $(CFLAGS) -c lex.yy.c

y.tab.o: y.tab.c
	$(CC) $(CFLAGS) -DYYDEBUG=1 -c y.tab.c

permsyms.def.c: symtabgen permsyms.def
	./symtabgen permsyms.def

lex.yy.c: lexer.l y.tab.h
	flex -d lexer.l

y.tab.%: parser.y am1.h symtab.h
	bison $(BISONFLAGS) -o y.tab.c -d parser.y

am1.o: am1.c am1.h symtab.h y.tab.h optimizer.h preprocess.h
	$(CC) $(CFLAGS) -c am1.c

optimizer.o: optimizer.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optimizer.c

am1-test.o: am1.c am1.h symtab.h y.tab.h optimizer.h preprocess.h
	$(CC) $(CFLAGS) -DAM1_TEST_SWITCHES -c am1.c -o am1-test.o

optimizer-test.o: optimizer.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -DAM1_TEST_SWITCHES -c optimizer.c -o optimizer-test.o

optdecode.o: optdecode.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optdecode.c

optrefs.o: optrefs.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optrefs.c

optflow.o: optflow.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optflow.c

optreturn.o: optreturn.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optreturn.c

optroutine.o: optroutine.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optroutine.c

optcallgraph.o: optcallgraph.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optcallgraph.c

optstrings.o: optstrings.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optstrings.c

optrules.o: optrules.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optrules.c

optshare.o: optshare.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optshare.c

optregion.o: optregion.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optregion.c

optreport.o: optreport.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optreport.c

opttransform.o: opttransform.c optimizer.h am1.h symtab.h y.tab.h
	$(CC) $(CFLAGS) -c opttransform.c

optvalue.o: optvalue.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optvalue.c

optpreserve.o: optpreserve.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optpreserve.c

optscratch.o: optscratch.c optimizer.h am1.h symtab.h y.tab.h
	$(CC) $(CFLAGS) -c optscratch.c

optguess.o: optguess.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optguess.c

optspeed.o: optspeed.c optimizer.h am1.h y.tab.h
	$(CC) $(CFLAGS) -c optspeed.c

optwindow.o: optwindow.c optimizer.h am1.h symtab.h y.tab.h
	$(CC) $(CFLAGS) -c optwindow.c

optrelayout.o: optrelayout.c optimizer.h am1.h symtab.h y.tab.h
	$(CC) $(CFLAGS) -c optrelayout.c

flexoConversion.o: $(UTILLIBS)/flexoConversion.c $(UTILLIBS)/flexoConversion.h
	$(CC) $(CFLAGS) -c $(UTILLIBS)/flexoConversion.c -o flexoConversion.o

parsefns.o: parsefns.c am1.h y.tab.h
	$(CC) $(CFLAGS) -c parsefns.c

eval.o: eval.c am1.h y.tab.h
	$(CC) $(CFLAGS) -c eval.c

maccodegen.o: maccodegen.c am1.h y.tab.h
	$(CC) $(CFLAGS) -c maccodegen.c

bincodegen.o: bincodegen.c am1.h y.tab.h font5x7.h xldr.h
	$(CC) $(CFLAGS) -c bincodegen.c

listcodegen.o: listcodegen.c am1.h y.tab.h $(UTILLIBS)/flexoConversion.h
	$(CC) $(CFLAGS) -c listcodegen.c

mapcodegen.o: mapcodegen.c am1.h symtab.h preprocess.h
	$(CC) $(CFLAGS) -c mapcodegen.c

srccodegen.o: srccodegen.c optimizer.h am1.h y.tab.h type340chars.h preprocess.h $(UTILLIBS)/flexoConversion.h
	$(CC) $(CFLAGS) -c srccodegen.c

testcodegen.o: testcodegen.c am1.h y.tab.h
	$(CC) $(CFLAGS) -c testcodegen.c

ovlcodegen.o: ovlcodegen.c am1.h symtab.h y.tab.h
	$(CC) $(CFLAGS) -c ovlcodegen.c

preprocess.o: preprocess.c preprocess.h
	$(CC) $(CFLAGS) -c preprocess.c

listSymtab.o: listSymtab.c am1.h symtab.h y.tab.h
	$(CC) $(CFLAGS) -c listSymtab.c

symtabgen: symtabgen.c am1.h symtab.o
	$(CC) $(CFLAGS) -o symtabgen symtabgen.c symtab.o

symtab.o: symtab.c symtab.h
	$(CC) $(CFLAGS) -c symtab.c

cvtxldr: cvtxldr.c
	$(CC) $(CFLAGS) -o cvtxldr cvtxldr.c

xldr: cvtxldr
	$(MACRO) xldr.src
	cvtxldr xldr.lst >xldr.h
