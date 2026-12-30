# manboy recurses too deeply for the usual stack, it needs -stack 20000.
PROGRAMS = $(filter-out manboy*.a60, $(wildcard *.a60))

all:
	for f in $(PROGRAMS); do a60 -O $$f || exit 1; done
	a60 -O -stack 20000 manboy.a60
	a60 -O -stack 33600 -callstack 22000 manboy13.a60

clean:
	rm -f *.rim *.ovl *.am1 *.c >/dev/null 2>&1
	cd Provers; make clean

.PHONY: all clean
