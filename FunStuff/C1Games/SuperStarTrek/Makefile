CC=../../c1
CFLAGS=-O

SRCFILES= ai.c \
	battle.c \
	events.c \
	finish.c \
	moving.c \
	osx.c \
	planets.c \
	reports.c \
	setup.c \
	sst.c

sst:  $(SRCFILES) sst.h
	$(CC) $(CFLAGS) -o sst $(SRCFILES)

clean:
	-rm -f *.am1 *.rim *.ovl >/dev/null 2>&1
