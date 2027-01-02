# bits.bli is compiled with the am1 source ones.am1, which clean keeps.
PROGRAMS = $(filter-out bits.bli, $(wildcard *.bli))

all:
	for f in $(PROGRAMS); do bliss -O $$f || exit 1; done
	bliss -O bits.bli ones.am1

clean:
	rm -f *.rim *.ovl *.c $(patsubst %.bli, %.am1, $(wildcard *.bli)) >/dev/null 2>&1

.PHONY: all clean
