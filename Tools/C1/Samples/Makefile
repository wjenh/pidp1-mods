all:
	for f in *.c; do c1 -O $$f; done
	cd Type30; make
	cd Type340; make

clean:
	rm -f *.rim *.am1 >/dev/null 2>&1
	cd Type30; make clean
	cd Type340; make clean
