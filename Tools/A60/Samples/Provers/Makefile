all:
	for f in wangSolver resolve prawitz maslov; do a60 -O $$f.a60 || exit 1; done

clean:
	rm -f *.rim *.ovl *.am1 *.c >/dev/null 2>&1

.PHONY: all clean
