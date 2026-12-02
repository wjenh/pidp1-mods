CC = c1
CFLAGS = -O

all: fortune.rim make_index.rim
	@echo You need to run make_index.rim on the pidp-1

fortune.rim: fortune.c fortune.h
	$(CC) $(CFLAGS) fortune.c

make_index.rim: make_index.c fortune.h
	$(CC) $(CFLAGS) make_index.c

clean:
	-rm -f *.am1 *.rim *.ovl >/dev/null 2>&1
